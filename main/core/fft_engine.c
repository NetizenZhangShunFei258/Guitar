#include "fft_engine.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_heap_caps.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

#define NORM_MARGIN 1.2f  // 归一化余量，>1 时峰值不顶满屏幕

static const char *TAG = "FFT";

static size_t   s_n = 0;
static uint32_t s_fs = 0;
static float   *s_window = NULL;
static float   *s_re = NULL;
static float   *s_im = NULL;
static float   *s_mag = NULL;
static float   *s_hps = NULL;
static float   *s_twid_re = NULL;
static float   *s_twid_im = NULL;
static int      s_rev_bits = 0;
static int      s_prev_pk = -1;
static float    s_prev_phase = 0.0f;

static void make_window(float *w, int n)
{
    for (int i = 0; i < n; i++) {
        w[i] = 0.5f - 0.5f * cosf(2.0f * M_PI * i / (n - 1));
    }
}

static void make_twiddle(float *wr, float *wi, int n)
{
    for (int k = 0; k < n / 2; k++) {
        float angle = -2.0f * M_PI * k / n;
        wr[k] = cosf(angle);
        wi[k] = sinf(angle);
    }
}

static int reverse_bits(int x, int bits)
{
    int r = 0;
    for (int i = 0; i < bits; i++) {
        r = (r << 1) | (x & 1);
        x >>= 1;
    }
    return r;
}

static void fft_radix2(float *re, float *im, int n)
{
    int log2_n = 0;
    while ((1 << log2_n) < n) log2_n++;

    for (int i = 0; i < n; i++) {
        int j = reverse_bits(i, log2_n);
        if (i < j) {
            float tr = re[i]; re[i] = re[j]; re[j] = tr;
            float ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }

    for (int len = 2; len <= n; len <<= 1) {
        int half = len / 2;
        int step = n / len;
        for (int i = 0; i < n; i += len) {
            for (int j = 0; j < half; j++) {
                int tw_idx = j * step;
                float wr = s_twid_re[tw_idx];
                float wi = s_twid_im[tw_idx];
                int a = i + j;
                int b = i + j + half;
                float tr = wr * re[b] - wi * im[b];
                float ti = wr * im[b] + wi * re[b];
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] = re[a] + tr;
                im[a] = im[a] + ti;
            }
        }
    }
}

static int hps_find_peak(const float *mag, int n_bins)
{
    int downsamples = 4;
    int max_bin = n_bins / downsamples;
    memset(s_hps, 0, max_bin * sizeof(float));

    for (int i = 0; i < max_bin; i++) {
        float prod = 1.0f;
        for (int d = 1; d <= downsamples; d++) {
            int idx = i * d;
            if (idx >= n_bins) break;
            prod *= mag[idx];
        }
        s_hps[i] = prod;
    }

    int start = (int)(70.0f * s_n / s_fs);  // 70Hz起，避开50Hz工频干扰
    if (start < 1) start = 1;

    for (int i = start; i < max_bin; i++) {
        float bias = 1.0f;
        if (i > 200) {
            bias = 1.0f - 0.75f * (float)(i - 200) / (float)(max_bin - 200);
            if (bias < 0.25f) bias = 0.25f;
        }
        s_hps[i] *= bias;
    }

    int best = start;
    float best_val = 0.0f;
    for (int i = start; i < max_bin; i++) {
        if (s_hps[i] > best_val) {
            best_val = s_hps[i];
            best = i;
        }
    }
    return best;
}

static float phase_interp(float *re, float *im, int k, int n, int fs, int hop)
{
    if (k < 0 || k >= n / 2) {
        return k * (float)fs / n;
    }

    float phi = atan2f(im[k], re[k]);
    float freq_bin = k * (float)fs / n;

    if (s_prev_pk == k) {
        float dphi = phi - s_prev_phase;
        float expected = 2.0f * M_PI * hop * k / n;
        dphi -= expected;
        while (dphi >  M_PI) dphi -= 2.0f * M_PI;
        while (dphi < -M_PI) dphi += 2.0f * M_PI;
        float delta = dphi * n / (2.0f * M_PI * hop);
        freq_bin = (k + delta) * (float)fs / n;
    }

    s_prev_pk = k;
    s_prev_phase = phi;

    return freq_bin;
}

void fft_engine_init(size_t fft_size, uint32_t sample_rate)
{
    s_n = fft_size;
    s_fs = sample_rate;

    size_t fb_n = sizeof(float) * fft_size;
    size_t fb_h = sizeof(float) * fft_size / 2;

    uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

    s_re     = heap_caps_malloc(fb_n, caps);
    s_im     = heap_caps_malloc(fb_n, caps);
    s_mag    = heap_caps_malloc(fb_h, caps);
    s_hps    = heap_caps_malloc(fb_h, caps);
    s_window = heap_caps_malloc(fb_n, caps);
    s_twid_re = heap_caps_malloc(fb_h, caps);
    s_twid_im = heap_caps_malloc(fb_h, caps);

    if (!s_re || !s_im || !s_mag || !s_window || !s_twid_re || !s_twid_im) {
        ESP_LOGE(TAG, "PSRAM alloc failed, falling back to SRAM");
        free(s_re); free(s_im); free(s_mag); free(s_hps);
        free(s_window); free(s_twid_re); free(s_twid_im);
        s_re     = malloc(fb_n);
        s_im     = malloc(fb_n);
        s_mag    = malloc(fb_h);
        s_hps    = malloc(fb_h);
        s_window = malloc(fb_n);
        s_twid_re = malloc(fb_h);
        s_twid_im = malloc(fb_h);
    }

    make_window(s_window, fft_size);
    make_twiddle(s_twid_re, s_twid_im, fft_size);

    int bits = 0;
    while ((1 << bits) < (int)fft_size) bits++;
    s_rev_bits = bits;

    s_prev_pk = -1;
    s_prev_phase = 0.0f;

    ESP_LOGI(TAG, "FFT engine: N=%u fs=%lu Hz", (unsigned)fft_size, (unsigned long)sample_rate);
}

void fft_engine_deinit(void)
{
    free(s_re); free(s_im); free(s_mag); free(s_hps);
    free(s_window); free(s_twid_re); free(s_twid_im);
}

void fft_engine_process(const int16_t *pcm, size_t len, fft_result_t *out)
{
    if (!s_re || !s_im || !s_mag) return;

    size_t n = len < s_n ? len : s_n;

    int16_t pcm_max = 1;
    for (size_t i = 0; i < n; i++) {
        int16_t a = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (a > pcm_max) pcm_max = a;
    }

    for (size_t i = 0; i < n; i++) {
        s_re[i] = (float)pcm[i] * s_window[i] / (float)pcm_max;
        s_im[i] = 0.0f;
    }
    for (size_t i = n; i < s_n; i++) {
        s_re[i] = 0.0f;
        s_im[i] = 0.0f;
    }

    fft_radix2(s_re, s_im, s_n);

    float max_mag = 0.0f;
    int half = s_n / 2;
    for (int k = 0; k < half; k++) {
        float m = sqrtf(s_re[k] * s_re[k] + s_im[k] * s_im[k]);
        s_mag[k] = m;
        if (m > max_mag) max_mag = m;
    }

    int peak = hps_find_peak(s_mag, half);

    float bin_res = (float)s_fs / s_n;
    float freq = phase_interp(s_re, s_im, peak, s_n, s_fs, s_n);

    /* 谐波误检修正: 若检测频率为某弦的2或3次谐波且基频仍有能量，则降级回基频 */
    static const float g_string_freqs[] = {
        82.41f, 110.00f, 146.83f, 196.00f, 246.94f, 329.63f
    };
    float freq_raw = freq;
    for (int s = 0; s < 6; s++) {
        float fund = g_string_freqs[s];
        for (int m = 2; m <= 3; m++) {
            float harm = fund * (float)m;
            if (fabsf(freq_raw - harm) > 8.0f) continue;
            int fund_bin = (int)(fund / bin_res + 0.5f);
            int harm_bin = (int)(harm / bin_res + 0.5f);
            if (fund_bin > 0 && harm_bin < half) {
                if (s_mag[fund_bin] > 0.15f * s_mag[harm_bin]) {
                    freq = phase_interp(s_re, s_im, fund_bin, s_n, s_fs, s_n);
                    peak = fund_bin;
                    break;
                }
            }
        }
        if (freq < freq_raw * 0.8f) break;
    }

    /* 显示归一化: 仅取可见频率范围(50Hz起)内的最大值做分母，排除低频干扰 */
    int disp_start = (int)(50.0f * s_n / s_fs);
    float disp_max = 0.0f;
    for (int k = disp_start; k < FFT_MAG_USED && k < half; k++) {
        if (s_mag[k] > disp_max) disp_max = s_mag[k];
    }

    int conf_peak = (peak > 0) ? peak : hps_find_peak(s_mag, half);
    float confidence = 0.0f;
    if (conf_peak > 0 && max_mag > 0.0f) {
        float pk_m = s_mag[conf_peak];
        float sum = 0.0f;
        int cnt = 0;
        for (int k = 1; k < half; k++) {
            if (k < conf_peak - 5 || k > conf_peak + 5) {
                sum += s_mag[k];
                cnt++;
            }
        }
        float avg = sum / (float)cnt;
        if (avg > 0.0f) {
            confidence = 1.0f - avg / pk_m;
            if (confidence < 0.0f) confidence = 0.0f;
        }
    }

    out->freq_hz        = freq;
    out->confidence     = confidence;
    out->signal_detected = (confidence > 0.3f);
    out->magnitude_len  = FFT_MAG_USED;

    float norm_ref = disp_max * NORM_MARGIN;
    if (norm_ref < 1.0f) norm_ref = 1.0f;

    for (size_t i = 0; i < FFT_MAG_USED && i < (size_t)half; i++) {
        float val = s_mag[i] / norm_ref;
        out->magnitude[i] = val * val;
    }
}

float fft_engine_get_rms(const int16_t *pcm, size_t len)
{
    float sum = 0.0f;
    for (size_t i = 0; i < len; i++) {
        float s = (float)pcm[i] / 32768.0f;
        sum += s * s;
    }
    return sqrtf(sum / (float)len);
}
