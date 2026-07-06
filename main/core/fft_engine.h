#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FFT_SIZE      16384
#define FFT_MAG_LEN   (FFT_SIZE / 2)
#define FFT_MAG_USED  512

typedef struct {
    float freq_hz;
    float confidence;
    float magnitude[FFT_MAG_USED];
    size_t magnitude_len;
    bool signal_detected;
} fft_result_t;

void fft_engine_init(size_t fft_size, uint32_t sample_rate);
void fft_engine_deinit(void);
void fft_engine_process(const int16_t *pcm, size_t len, fft_result_t *out);
float fft_engine_get_rms(const int16_t *pcm, size_t len);

#ifdef __cplusplus
}
#endif
