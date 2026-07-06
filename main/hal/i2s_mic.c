#include "i2s_mic.h"

#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <math.h>

#define I2S_MIC_BCLK_IO GPIO_NUM_5
#define I2S_MIC_WS_IO   GPIO_NUM_6
#define I2S_MIC_DATA_IO GPIO_NUM_4

static const char *TAG = "I2S_MIC";//这个文件打印的日志带有I2S_MIC标签

static i2s_chan_handle_t s_chan = NULL;//I2S硬件通道句柄
static TaskHandle_t s_task = NULL;//后台采集任务的句柄
static i2s_mic_callback_t s_callback = NULL;//函数指针
static void *s_callback_ctx = NULL;//回调上下文参数
static int16_t *s_buffer = NULL;
static size_t s_buf_len = 0;
static float s_rms = 0.0f;

static void capture_task(void *arg)
{
    (void)arg;

    int diag_cnt = 0;

    while (1) {
        size_t bytes_read = 0;//记录读取多少个字节
        esp_err_t ret = i2s_channel_read(s_chan, s_buffer,//从I2S外设DMA缓冲区读数据到s_buffer
                                          s_buf_len * sizeof(int16_t),
                                          &bytes_read, portMAX_DELAY);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "i2s_channel_read err: %s", esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }//函数阻塞到DMA读满32768字节才返回，FFT需要16384个点的数据才能变换

        size_t samples = bytes_read / sizeof(int16_t);
        if (samples > s_buf_len) samples = s_buf_len;//溢出时截断

        float sum_sq = 0.0f;
        float peak_val = 0.0f;
        for (size_t i = 0; i < samples; i++) {
            float norm = (float)s_buffer[i] / 32768.0f;//麦克风原始值归一化
            sum_sq += norm * norm;//主频240MHZ，16384次循环要几十微秒
            float an = norm < 0.0f ? -norm : norm;
            if (an > peak_val) peak_val = an;//记录最大振幅，用于日志调试说明数据是否失真
        }
        s_rms = sqrtf(sum_sq / (float)samples);//RMS记录响度，过小说明算出的频率是噪声

        if (diag_cnt++ % 4 == 0 && samples >= 8) { //4次循环且至少8个数据打印一次，用于调试
            ESP_LOGI(TAG, "Raw[0..7]: %d %d %d %d %d %d %d %d  peak=%.4f rms=%.4f",
                     s_buffer[0], s_buffer[1], s_buffer[2], s_buffer[3],
                     s_buffer[4], s_buffer[5], s_buffer[6], s_buffer[7],
                     (double)peak_val, (double)s_rms);
        }

        if (s_callback && samples > 0) {
            s_callback(s_buffer, samples, s_callback_ctx);
        }
    }
}
//I2S麦克风采集数据流程：声音产生气压变化，推动硅基微型振膜使电容变化，产生毫伏级电压，
//和幅度一致。INMP441内部把模拟电压发送到调制器，每秒产生百万次脉冲，用01的密度表示电压高低
//最后变成24位低速高精度的ADC24位采样值，只有高16位有用
//SCK是ESP32发给麦克风控制输出频率，WS是字选，交替切换1左右声道，SD是数据，麦克风发给ESP32的
//24位输出

//该任务运行在core 1，栈大小16KB，干4件事：
//1.等麦克风数据，阻塞等待直到DMA搬满16384个样本
//2.计算音量，遍历样本，算出RMS和峰值，存到全局变量
//3.输出日志，4秒打印8个原始值
//4.交数据，调用s_callback，把数据传给下一环

esp_err_t i2s_mic_init(uint32_t sample_rate, size_t buf_len)
{
//采样率16000>2*310，满足奈奎斯特定理，而且是常用音频采样率
//数组长度16384是FFT算一次需要的点数，耗时1.024秒
//频率分辨率为（采样率/采样点数）=16000/16384，接近1Hz，若两个频率之差小于1Hz则无法分辨
    s_buf_len = buf_len;

    s_buffer = heap_caps_malloc(buf_len * sizeof(int16_t),
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_buffer) {
        s_buffer = malloc(buf_len * sizeof(int16_t));
    }
    if (!s_buffer) {
        return ESP_ERR_NO_MEM;
    }
//分配内存
//从PSRAM分配32KB=buf_len*sizeof(int16_t)内存，失败就从SRAM分配，再失败返回错误码
//SRAM在芯片内部，大小512KB，速度为240MHz，CPU能直接读写，适合放栈、任务控制块、WiFi缓冲
//PSRAM在芯片外部，大小8MB，速度80MHz，走SPI总线，CPU通过cache间接访问，适合放大数组、
//framebuffer、FFT缓冲区

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,
                                                              I2S_ROLE_MASTER);
    esp_err_t ret = i2s_new_channel(&chan_cfg, NULL, &s_chan);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel failed");
        return ret;
    }

//创建i2s通道
//I2S_NUM_0：ESP32S3有2个i2s硬件控制器，选0号
//I2S_ROLE_MASTER:ESP32作为主机，SCK和WS由ESP32生成，麦克风跟随

    i2s_std_slot_config_t slot_cfg =
        I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);//取高16位，标准I2S格式
    slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;//每个声道占32个SCK周期
    slot_cfg.ws_width = 32;//信号宽度为32周期，与上文对应
    slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;//只采集左声道数据

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
//计算I2S内部分频系数，输入16000，算出SCK频率=16000*2（左右）*32（每个声道的位数）=1.024MHz
//把ESP32内部160MHz时钟源分频得1.024MHz
        .slot_cfg = slot_cfg,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,//主时钟，输出音频时会用到
            .bclk = I2S_MIC_BCLK_IO,//SCK位时钟
            .ws   = I2S_MIC_WS_IO,//
            .dout = I2S_GPIO_UNUSED,//发出数据的引脚
            .din  = I2S_MIC_DATA_IO,
            .invert_flags = {//3个翻转开关，控制3根时钟线的相位
                .mclk_inv = false,//不使用，是否翻转无所谓
                .bclk_inv = false,//SCK上升沿ESP32采样，下降沿麦克风换数据，是标准I2S时序，不翻转
                .ws_inv   = true,//L/R是物理右声道，slot_mask=LEFT是只读左声道，不翻转就全是0
            },
        },
    };
    ret = i2s_channel_init_std_mode(s_chan, &std_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_init_std_mode failed");
        return ret;
    }

    ESP_LOGI(TAG, "I2S mic init OK, fs=%luHz buf=%u", sample_rate, (unsigned)buf_len);
    return ESP_OK;
}

esp_err_t i2s_mic_start(void)
{
    if (!s_chan) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = i2s_channel_enable(s_chan);
    if (ret != ESP_OK) return ret;

    xTaskCreatePinnedToCore(capture_task, "i2s_cap", 16384, NULL, 6, &s_task, 1);
    return ESP_OK;
}

esp_err_t i2s_mic_stop(void)
{
    if (s_task) {
        vTaskDelete(s_task);
        s_task = NULL;
    }
    if (s_chan) {
        i2s_channel_disable(s_chan);
    }
    return ESP_OK;
}

esp_err_t i2s_mic_register_callback(i2s_mic_callback_t cb, void *ctx)
{
    s_callback = cb;
    s_callback_ctx = ctx;
    return ESP_OK;
}

float i2s_mic_get_rms(void)
{
    return s_rms;
}
//介绍iis协议
//SCK：ESP32输出连续方波，上升沿时ESP32读一位数据，下降沿时候麦克风换一位数据，电平稳定半个
//周期，不容易出错
//WS：ESP32输出方波，标记声道。低电平时SD上传左声道数据，高电平时上传右声道数据
//WS在SCK下降沿变化，等一个SCK周期，第一个数据位出现在SD，给接收方准备时间
//L/R是静态电平，低电平是左声道，高电平右声道
//I2S一帧（一个完整周期）包含两个声道的数据，先左声道后右声道，在L/R接高电平的情况下，左声道
//数据全部为0，右声道有数据
//WS是帧同步信号，告诉接收方每个采样值的边界在哪，下降沿采集左声道数据，上升沿采集右声道数据