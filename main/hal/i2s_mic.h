#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*i2s_mic_callback_t)(const int16_t *data, size_t len, void *ctx);

esp_err_t i2s_mic_init(uint32_t sample_rate, size_t buf_len);
esp_err_t i2s_mic_start(void);
esp_err_t i2s_mic_stop(void);
esp_err_t i2s_mic_register_callback(i2s_mic_callback_t cb, void *ctx);
float i2s_mic_get_rms(void);

#ifdef __cplusplus
}
#endif
