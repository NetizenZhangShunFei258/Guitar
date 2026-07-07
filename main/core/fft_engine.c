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

static size_t   s_n = 0;//FFT点数，大小8字节
static uint32_t s_fs = 0;//采样率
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
//周期为n-1的余弦函数
//FFT把采样点当做圆环，若不乘窗函数的话，假设样本[16383]=10000，样本[0]=-10000，两者之间存在
//跳变，经过FFT后被算作高频分量，产生频率泄露，用采样值*hann窗之后，环的接口处都是0，没有跳变
//会导致分辨能力从1Hz降低到2Hz

static void make_twiddle(float *wr, float *wi, int n)
{
    for (int k = 0; k < n / 2; k++) {
        float angle = -2.0f * M_PI * k / n;
        wr[k] = cosf(angle);
        wi[k] = sinf(angle);
    }
}   
//旋转因子，用于fft_radix2()蝶形运算时查表

static int reverse_bits(int x, int bits)
{
    int r = 0;
    for (int i = 0; i < bits; i++) {
        r = (r << 1) | (x & 1);
        x >>= 1;
    }
    return r;
}
//把x的二进制位倒置，若x=011，则r=110，重排后偶索引和奇索引正好分组

static void fft_radix2(float *re, float *im, int n)
{
    int log2_n = 0;
    while ((1 << log2_n) < n) log2_n++;//n=16384，算出蝶形运算的次数=log2 16384=14

    for (int i = 0; i < n; i++) {
        int j = reverse_bits(i, log2_n);
        if (i < j) {
            float tr = re[i]; re[i] = re[j]; re[j] = tr;
            float ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }//数组按位反转顺序排列

    for (int len = 2; len <= n; len <<= 1) {//len=14，蝶形运算的次数
        int half = len / 2;
        int step = n / len;
        for (int i = 0; i < n; i += len) {
            for (int j = 0; j < half; j++) {
                int tw_idx = j * step;
                float wr = s_twid_re[tw_idx];//旋转因子
                float wi = s_twid_im[tw_idx];//s_twid_re[i]=cos(-2π*i/16384)
                int a = i + j;
                int b = i + j + half;
                float tr = wr * re[b] - wi * im[b];
                float ti = wr * im[b] + wi * re[b];
                re[b] = re[a] - tr;//re[b],im[b]为采样数据
                im[b] = im[a] - ti;//虚部储存相位信息，用于相位插值
                re[a] = re[a] + tr;
                im[a] = im[a] + ti;
            }
        }
    }
}

static int hps_find_peak(const float *mag, int n_bins)//hps:谐波积谱，把同一个基频对应
//位置的几个谐波幅度相乘，乘积大则说明可能是真的基频
//mag:幅度谱数组，有8192元素，存储一个频率bin的赋值，n_bins为数组长度=8192
//bin=频率桶，把0-8000Hz分成8192等份，每份是一个bin，宽度为0.977Hz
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
    //start=50.f*16384*16000=51，将频率低于51Hz的信号判定为噪声

    for (int i = start; i < max_bin; i++) {
        float bias = 1.0f;
        if (i > 200) {
            bias = 1.0f - 0.75f * (float)(i - 200) / (float)(max_bin - 200);
            if (bias < 0.25f) bias = 0.25f;
        }
        s_hps[i] *= bias;
    }
    //从bin200（约为390Hz）开始，乘从1.0降低到0.25的系数，降低HPS分数高的高频噪声

    int best = start;
    float best_val = 0.0f;
    for (int i = start; i < max_bin; i++) {
        if (s_hps[i] > best_val) {
            best_val = s_hps[i];
            best = i;
        }
    }
    return best;//best为基频的bin号，但是bin分辨率只有0.98Hz，用相位插值法能用bin算出精准频率
}

static float phase_interp(float *re, float *im, int k, int n, int fs, int hop)
//re-FFT输出实部数组，im-FFT输出虚部数组，k-HPS找到的基频bin号，n-FFT点数，fs-采样率，hop-两帧之间
//的样本间隔=16384
{
    if (k < 0 || k >= n / 2) {//bin>n/2为非法bin号，退化不插值，正常情况不执行该分支
        return k * (float)fs / n;
    }

    float phi = atan2f(im[k], re[k]);//取复数的相位角
    float freq_bin = k * (float)fs / n;//计算粗频率，若k=112,112*16000/16384=109.375Hz

    if (s_prev_pk == k) {
        float dphi = phi - s_prev_phase;//两帧之间bin相位差
        float expected = 2.0f * M_PI * hop * k / n;//若信号频率为bin中心频率，hop=2πk
        dphi -= expected;
        while (dphi >  M_PI) dphi -= 2.0f * M_PI;//差值归一化
        while (dphi < -M_PI) dphi += 2.0f * M_PI;
        float delta = dphi * n / (2.0f * M_PI * hop);//相位差/时间，换算成bin单位
        freq_bin = (k + delta) * (float)fs / n;//加上偏移量算出精准频率，如(112+0.3)*0.977=109.67Hz,而非109.375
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

    s_re     = heap_caps_malloc(fb_n, caps);//采样值，频率实部
    s_im     = heap_caps_malloc(fb_n, caps);//频率虚部
    s_mag    = heap_caps_malloc(fb_h, caps);//幅度谱
    s_hps    = heap_caps_malloc(fb_h, caps);//HPS产物
    s_window = heap_caps_malloc(fb_n, caps);//窗系数
    s_twid_re = heap_caps_malloc(fb_h, caps);//旋转因子实部
    s_twid_im = heap_caps_malloc(fb_h, caps);//旋转因子虚部
    //分配FFT缓冲区，从PSRAM优先分配，fb—_n=64KB,fb_h=32KB
    if (!s_re || !s_im || !s_mag || !s_window || !s_twid_re || !s_twid_im) {
        ESP_LOGE(TAG, "PSRAM alloc failed, using malloc");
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
        float m = sqrtf(s_re[k] * s_re[k] + s_im[k] * s_im[k]);//复数转为幅度
        s_mag[k] = m;
        if (m > max_mag) max_mag = m;//计算幅度最大值
    }

    int peak = hps_find_peak(s_mag, half);

    float bin_res = (float)s_fs / s_n;
    float freq = phase_interp(s_re, s_im, peak, s_n, s_fs, s_n);

    static const float g_string_freqs[] = {
        82.41f, 110.00f, 146.83f, 196.00f, 246.94f, 329.63f
    };
    float freq_raw = freq;//备份HPS+相位插值结果
    for (int s = 0; s < 6; s++) {//遍历6根弦
        float fund = g_string_freqs[s];//检测基频
        for (int m = 2; m <= 3; m++) {//检测高次谐波
            float harm = fund * (float)m;
            if (fabsf(freq_raw - harm) > 8.0f) continue;//频率比谐波高8Hz，跳过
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

float fft_engine_get_rms(const int16_t *pcm, size_t len)//归一化
{
    float sum = 0.0f;
    for (size_t i = 0; i < len; i++) {
        float s = (float)pcm[i] / 32768.0f;
        sum += s * s;
    }
    return sqrtf(sum / (float)len);
}
