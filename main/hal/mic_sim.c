#include "mic_sim.h"

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>

static const char *TAG = "SIM_MIC";

#define SIM_SAMPLE_RATE 16000
#define SIM_BUF_LEN     16384

static i2s_mic_callback_t s_callback = NULL;
static void *s_callback_ctx = NULL;
static TaskHandle_t s_task = NULL;
static float s_freq_hz = 110.0f;
static float s_phase = 0.0f;
static int16_t *s_buffer = NULL;
static float s_rms = 0.0f;

static void sim_task(void *arg)
{
    (void)arg;
    float two_pi = 2.0f * 3.14159265f;
    float phase_inc = two_pi * s_freq_hz / SIM_SAMPLE_RATE;
    float max_amp = 0.0f;

    while (1) {
        float sum_sq = 0.0f;
        max_amp = 0.0f;

        for (size_t i = 0; i < SIM_BUF_LEN; i++) {
            float val  = 1.00f * sinf(s_phase);
            val       += 0.55f * sinf(2.0f * s_phase);
            val       += 0.30f * sinf(3.0f * s_phase);
            val       += 0.12f * sinf(4.0f * s_phase);
            val       /= 1.97f;

            s_buffer[i] = (int16_t)(val * 28000.0f);

            float f = val;
            if (f < 0.0f) f = -f;
            if (f > max_amp) max_amp = f;
            sum_sq += val * val;

            s_phase += phase_inc;
            if (s_phase >= two_pi) s_phase -= two_pi;
        }

        s_rms = sqrtf(sum_sq / SIM_BUF_LEN);

        if (s_callback) {
            s_callback(s_buffer, SIM_BUF_LEN, s_callback_ctx);
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

esp_err_t mic_sim_init(float freq_hz)
{
    s_freq_hz = freq_hz;

    s_buffer = heap_caps_malloc(SIM_BUF_LEN * sizeof(int16_t),
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_buffer) {
        s_buffer = malloc(SIM_BUF_LEN * sizeof(int16_t));
    }
    if (!s_buffer) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Simulation init, freq=%.1f Hz", (double)freq_hz);
    return ESP_OK;
}

void mic_sim_start(void)
{
    if (s_task) return;
    xTaskCreatePinnedToCore(sim_task, "mic_sim", 16384, NULL, 5, &s_task, 1);
}

void mic_sim_register_callback(i2s_mic_callback_t cb, void *ctx)
{
    s_callback = cb;
    s_callback_ctx = ctx;
}

float mic_sim_get_rms(void)
{
    return s_rms;
}

void mic_sim_set_freq(float freq_hz)
{
    s_freq_hz = freq_hz;
}
