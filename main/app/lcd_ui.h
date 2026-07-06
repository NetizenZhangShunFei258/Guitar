#pragma once

#include "core/fft_engine.h"
#include "core/tuner.h"

void lcd_ui_show_splash(void);
void lcd_ui_update(const fft_result_t *fft, const tuner_result_t *tuner, float rms, const char *ip);
