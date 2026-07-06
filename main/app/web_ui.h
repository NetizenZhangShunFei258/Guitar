#pragma once

#include "esp_err.h"
#include "core/fft_engine.h"
#include "core/tuner.h"

esp_err_t web_ui_init(void);
void web_ui_update(const fft_result_t *fft, const tuner_result_t *tuner, float rms);
const char *web_ui_get_ip(void);
int web_ui_get_manual_idx(void);
