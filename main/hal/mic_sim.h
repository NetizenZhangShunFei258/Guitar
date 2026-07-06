#pragma once

#include "hal/i2s_mic.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t mic_sim_init(float freq_hz);
void mic_sim_start(void);
void mic_sim_register_callback(i2s_mic_callback_t cb, void *ctx);
float mic_sim_get_rms(void);
void mic_sim_set_freq(float freq_hz);

#ifdef __cplusplus
}
#endif
