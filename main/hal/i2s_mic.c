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

static const char *TAG = "I2S_MIC";

static i2s_chan_handle_t s_chan = NULL;
static TaskHandle_t s_task = NULL;
static i2s_mic_callback_t s_callback = NULL;
static void *s_callback_ctx = NULL;
static int16_t *s_buffer = NULL;
static size_t s_buf_len = 0;
static float s_rms = 0.0f;

static void capture_task(void *arg)
{
    (void)arg;

    int diag_cnt = 0;

    while (1) {
        size_t bytes_read = 0;
        esp_err_t ret = i2s_channel_read(s_chan, s_buffer,
                                          s_buf_len * sizeof(int16_t),
                                          &bytes_read, portMAX_DELAY);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "i2s_channel_read err: %s", esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        size_t samples = bytes_read / sizeof(int16_t);
        if (samples > s_buf_len) samples = s_buf_len;

        float sum_sq = 0.0f;
        float peak_val = 0.0f;
        for (size_t i = 0; i < samples; i++) {
            float norm = (float)s_buffer[i] / 32768.0f;
            sum_sq += norm * norm;
            float an = norm < 0.0f ? -norm : norm;
            if (an > peak_val) peak_val = an;
        }
        s_rms = sqrtf(sum_sq / (float)samples);

        if (diag_cnt++ % 4 == 0 && samples >= 8) {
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

esp_err_t i2s_mic_init(uint32_t sample_rate, size_t buf_len)
{
    s_buf_len = buf_len;

    s_buffer = heap_caps_malloc(buf_len * sizeof(int16_t),
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_buffer) {
        s_buffer = malloc(buf_len * sizeof(int16_t));
    }
    if (!s_buffer) {
        return ESP_ERR_NO_MEM;
    }

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,
                                                              I2S_ROLE_MASTER);
    esp_err_t ret = i2s_new_channel(&chan_cfg, NULL, &s_chan);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel failed");
        return ret;
    }

    i2s_std_slot_config_t slot_cfg =
        I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;  // INMP441 输出32 BCLK/声道
    slot_cfg.ws_width = 32;
    slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = slot_cfg,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = I2S_MIC_BCLK_IO,
            .ws   = I2S_MIC_WS_IO,
            .dout = I2S_GPIO_UNUSED,
            .din  = I2S_MIC_DATA_IO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv   = true,      // L/R=3.3V(右声道) + mask=LEFT → 翻转后读到数据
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
