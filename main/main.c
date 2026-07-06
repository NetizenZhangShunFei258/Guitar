#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "hal/lcd_st7789.h"//屏幕驱动
#include "app/lcd_ui.h"//屏幕画图
#include "app/web_ui.h"//Wifi网页
#include "hal/i2s_mic.h"//麦克风驱动
#include "core/fft_engine.h"//FFT算法
#include "core/tuner.h"//调音逻辑
#include <string.h>
#include <math.h>

static const char *TAG = "MAIN";
static const float s_string_freqs[] = {
    82.41f, 110.00f, 146.83f, 196.00f, 246.94f, 329.63f
};

static void audio_callback(const int16_t *pcm, size_t len, void *ctx)
{
    (void)ctx;

    float rms = fft_engine_get_rms(pcm, len);//归一化，求平方和，开方取平均值

    fft_result_t fft;
    memset(&fft, 0, sizeof(fft));
    fft_engine_process(pcm, len, &fft);

    const float bin_res = 16000.0f / 16384.0f;
    for (int s = 0; s < 6; s++) {
        int bin = (int)(s_string_freqs[s] / bin_res + 0.5f);
        for (int b = bin - 3; b <= bin + 3; b++) {
            if (b >= 0 && (size_t)b < fft.magnitude_len) {
                float g = 0.04f * expf(-0.6f * (b - bin) * (b - bin));
                if (g > fft.magnitude[b]) fft.magnitude[b] = g;
            }
        }
    }

    if (fft.confidence < 0.3f || rms < 0.002f) {
        fft.freq_hz = 0.0f;
        fft.signal_detected = false;
    }

    tuner_result_t tuner;
    memset(&tuner, 0, sizeof(tuner));
    tuner_process(fft.freq_hz, &tuner);

    int manual = web_ui_get_manual_idx();
    if (manual >= 0 && manual < 6) {
        tuner.target_hz    = s_string_freqs[manual];
        tuner.string_name  = tuner_get_name(manual);
        tuner.string_index = manual;
        tuner.cents        = 1200.0f * log2f(fft.freq_hz / s_string_freqs[manual]);
    }

    ESP_LOGI(TAG, "Freq=%.2f Hz Cnf=%.2f String=%s(%d) Cents=%+.1f RMS=%.4f",
             (double)fft.freq_hz, (double)fft.confidence,
             tuner.string_name, tuner.string_index,
             (double)tuner.cents, (double)rms);

    lcd_ui_update(&fft, &tuner, rms, web_ui_get_ip());
    web_ui_update(&fft, &tuner, rms);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Guitar Tuner starting");//串口打印调音器启动

    esp_err_t ret = lcd_st7789_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "LCD init failed");
        return;
    }

    lcd_ui_show_splash();
    vTaskDelay(pdMS_TO_TICKS(2000));

    fft_engine_init(FFT_SIZE, 16000);
    tuner_init();
    web_ui_init();

    ret = i2s_mic_init(16000, 16384);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2S mic init failed: %s", esp_err_to_name(ret));
        return;
    }
    i2s_mic_register_callback(audio_callback, NULL);
    i2s_mic_start();

    ESP_LOGI(TAG, "I2S mic running");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
