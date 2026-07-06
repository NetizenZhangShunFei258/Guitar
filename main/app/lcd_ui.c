#include "lcd_ui.h"

#include "hal/lcd_st7789.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

static const float s_string_freqs[6] = {
    82.41f, 110.00f, 146.83f, 196.00f, 246.94f, 329.63f
};

static const char *s_string_labels[6] = {
    "E2", "A2", "D3", "G3", "B3", "E4"
};

static const uint8_t font_5x7[][5] = {
    {0x1F,0x11,0x11,0x11,0x1F},
    {0x00,0x00,0x1F,0x00,0x00},
    {0x1D,0x15,0x15,0x15,0x17},
    {0x11,0x15,0x15,0x15,0x1F},
    {0x07,0x04,0x04,0x04,0x1F},
    {0x17,0x15,0x15,0x15,0x1D},
    {0x1F,0x15,0x15,0x15,0x1D},
    {0x01,0x01,0x01,0x01,0x1F},
    {0x1F,0x15,0x15,0x15,0x1F},
    {0x17,0x15,0x15,0x15,0x1F},
};

#define SPECT_X     8
#define SPECT_W     224
#define SPECT_Y     18
#define SPECT_H     140
#define FREQ_MIN    50.0f
#define FREQ_MAX    400.0f
#define BIN_RES     (16000.0f / 16384.0f)
#define BIN_OFFSET  ((int)(FREQ_MIN / BIN_RES))

static uint16_t g_bg, g_white, g_gold, g_green, g_red, g_cyan;
static uint16_t g_border, g_gray, g_dark;

static void set_color(uint16_t *c, uint8_t r, uint8_t g, uint8_t b)
{
    *c = lcd_st7789_rgb565(r, g, b);
}

static void draw_char_3x5(int x, int y, char ch, uint16_t color)
{
    if (ch == '.') {
        lcd_st7789_set_pixel(x + 1, y + 3, color);
        lcd_st7789_set_pixel(x + 2, y + 3, color);
        return;
    }
    if (ch == '+') {
        lcd_st7789_set_pixel(x + 2, y + 1, color);
        lcd_st7789_set_pixel(x + 2, y + 2, color);
        lcd_st7789_set_pixel(x + 2, y + 3, color);
        lcd_st7789_set_pixel(x + 0, y + 2, color);
        lcd_st7789_set_pixel(x + 1, y + 2, color);
        lcd_st7789_set_pixel(x + 3, y + 2, color);
        lcd_st7789_set_pixel(x + 4, y + 2, color);
        return;
    }
    if (ch == '-') {
        lcd_st7789_set_pixel(x + 0, y + 2, color);
        lcd_st7789_set_pixel(x + 1, y + 2, color);
        lcd_st7789_set_pixel(x + 2, y + 2, color);
        lcd_st7789_set_pixel(x + 3, y + 2, color);
        lcd_st7789_set_pixel(x + 4, y + 2, color);
        return;
    }
    if (ch < 'A' || ch > 'Z') {
        if (ch >= '0' && ch <= '9') {
            int idx = ch - '0';
            for (int col = 0; col < 5; col++) {
                uint8_t bits = font_5x7[idx][col];
                for (int row = 0; row < 5; row++) {
                    if (bits & (1 << row)) {
                        lcd_st7789_set_pixel(x + col, y + row, color);
                    }
                }
            }
        }
        return;
    }

    static const uint8_t alpha[26][5] = {
        [0]={0x0E,0x11,0x1F,0x11,0x11},
        [1]={0x1F,0x11,0x1E,0x11,0x1F},
        [2]={0x0E,0x11,0x10,0x11,0x0E},
        [3]={0x1C,0x12,0x11,0x12,0x1C},
        [4]={0x1F,0x10,0x1E,0x10,0x1F},
        [5]={0x1F,0x10,0x1E,0x10,0x10},
        [6]={0x0E,0x10,0x17,0x11,0x0E},
        [7]={0x11,0x11,0x1F,0x11,0x11},
        [8]={0x1F,0x04,0x04,0x04,0x1F},
        [9]={0x07,0x01,0x01,0x11,0x0E},
        [10]={0x11,0x12,0x1C,0x12,0x11},
        [11]={0x10,0x10,0x10,0x10,0x1F},
        [12]={0x11,0x1B,0x15,0x11,0x11},
        [13]={0x11,0x19,0x15,0x13,0x11},
        [14]={0x0E,0x11,0x11,0x11,0x0E},
        [15]={0x1E,0x11,0x1E,0x10,0x10},
        [16]={0x0E,0x11,0x15,0x12,0x0D},
        [17]={0x1E,0x11,0x1E,0x12,0x11},
        [18]={0x0F,0x10,0x0E,0x01,0x1E},
        [19]={0x1F,0x04,0x04,0x04,0x04},
        [20]={0x11,0x11,0x11,0x11,0x0E},
        [21]={0x11,0x11,0x11,0x0A,0x04},
        [22]={0x11,0x11,0x15,0x15,0x0A},
        [23]={0x11,0x0A,0x04,0x0A,0x11},
        [24]={0x11,0x11,0x0A,0x04,0x04},
        [25]={0x1F,0x02,0x04,0x08,0x1F},
    };
    int idx = ch - 'A';
    for (int col = 0; col < 5; col++) {
        uint8_t bits = alpha[idx][col];
        for (int row = 0; row < 5; row++) {
            if (bits & (1 << row)) {
                lcd_st7789_set_pixel(x + col, y + row, color);
            }
        }
    }
}

static void draw_str_3x5(int x, int y, const char *str, uint16_t color)
{
    while (*str) {
        draw_char_3x5(x, y, *str, color);
        x += 6;
        str++;
    }
}

static void draw_digit(int x, int y, char c, uint16_t color, int scale)
{
    if (c == '.') {
        for (int dy = 0; dy < 5 * scale; dy++) {
            for (int dx = 0; dx < 2 * scale; dx++) {
                if (dy >= 4 * scale) {
                    lcd_st7789_set_pixel(x + dx, y + dy, color);
                }
            }
        }
        return;
    }
    if (c == '-') {
        for (int dx = 0; dx < 5 * scale; dx++) {
            for (int dy = 0; dy < scale; dy++) {
                lcd_st7789_set_pixel(x + dx, y + dy + 2 * scale, color);
            }
        }
        return;
    }
    if (c < '0' || c > '9') return;
    int idx = c - '0';
    for (int col = 0; col < 5; col++) {
        uint8_t bits = font_5x7[idx][col];
        for (int row = 0; row < 7; row++) {
            if (bits & (1 << row)) {
                for (int dy = 0; dy < scale; dy++) {
                    for (int dx = 0; dx < scale; dx++) {
                        lcd_st7789_set_pixel(x + col * scale + dx,
                                             y + row * scale + dy, color);
                    }
                }
            }
        }
    }
}

static void draw_freq(float freq, int y, uint16_t color)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%.1f Hz", (double)freq);
    int scale = 3;
    int char_w = 5 * scale + 1;
    int len = (int)strlen(buf);
    int start_x = (240 - len * char_w) / 2;
    for (int i = 0; i < len; i++) {
        draw_digit(start_x + i * char_w, y, buf[i], color, scale);
    }
}

static void draw_spectrum(const float *mag, size_t mag_len)
{
    if (!mag || mag_len == 0) return;

    int base_y = SPECT_Y + SPECT_H;

    for (int px = 0; px < SPECT_W; px++) {
        float freq = FREQ_MIN + (float)px / SPECT_W * (FREQ_MAX - FREQ_MIN);
        int bin = (int)(freq / BIN_RES);
        if (bin < 0) bin = 0;
        if ((size_t)bin >= mag_len) bin = (int)mag_len - 1;

        float val = 0.0f;
        int start = bin - 1; if (start < 0) start = 0;
        int end = bin + 1; if ((size_t)end >= (int)mag_len) end = (int)mag_len - 1;
        for (int b = start; b <= end; b++) val += mag[b];
        val /= (float)(end - start + 1);
        if (val < 0.03f) val = 0.0f;

        int h = (int)(val * SPECT_H);
        if (h > SPECT_H) h = SPECT_H;
        if (h > 0) {
            int r = (int)(20 + val * 200);
            int g = (int)(20 + val * 210);
            int b = (int)(60 + val * 180);
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            uint16_t c = lcd_st7789_rgb565((uint8_t)r, (uint8_t)g, (uint8_t)b);
            lcd_st7789_fill_rect(SPECT_X + px, base_y - h, SPECT_X + px, base_y, c);
        }
    }

    for (int m = 0; m < 6; m++) {
        float frac = (s_string_freqs[m] - FREQ_MIN) / (FREQ_MAX - FREQ_MIN);
        int px = SPECT_X + (int)(frac * SPECT_W);
        if (px >= SPECT_X && px < SPECT_X + SPECT_W) {
            lcd_st7789_fill_rect(px, SPECT_Y, px, base_y, g_dark);
        }
    }

    for (int m = 0; m < 6; m++) {
        float frac = (s_string_freqs[m] - FREQ_MIN) / (FREQ_MAX - FREQ_MIN);
        int px = SPECT_X + (int)(frac * SPECT_W);
        if (px >= SPECT_X && px < SPECT_X + SPECT_W) {
            int label_x = px - 2;
            if (label_x < 0) label_x = 0;
            if (label_x > 240 - 14) label_x = 240 - 14;
            draw_str_3x5(label_x, 2, s_string_labels[m], g_gold);
            for (int ly = SPECT_Y; ly < base_y; ly += 4) {
                lcd_st7789_set_pixel(px, ly, g_gold);
            }
        }
    }
}

static void draw_axis_labels(void)
{
    int base_y = SPECT_Y + SPECT_H + 2;
    int ticks[] = {50, 100, 150, 200, 250, 300, 350, 400};
    for (int t = 0; t < 8; t++) {
        float frac = (ticks[t] - FREQ_MIN) / (FREQ_MAX - FREQ_MIN);
        int px = SPECT_X + (int)(frac * SPECT_W);
        if (px >= SPECT_X && px < SPECT_X + SPECT_W) {
            lcd_st7789_fill_rect(px, base_y - 1, px, base_y + 3, g_gray);

            char buf[4];
            int n = snprintf(buf, sizeof(buf), "%d", ticks[t]);
            int tx = px - n * 3;
            if (tx < 0) tx = 0;
            for (int i = 0; i < n; i++) {
                draw_char_3x5(tx + i * 6, base_y + 4, buf[i], g_gray);
            }
        }
    }
}

void lcd_ui_show_splash(void)
{
    uint16_t bg       = lcd_st7789_rgb565(10, 12, 28);
    uint16_t head_c0  = lcd_st7789_rgb565(70, 180, 255);
    uint16_t head_c1  = lcd_st7789_rgb565(40, 145, 235);
    uint16_t head_c2  = lcd_st7789_rgb565(18, 105, 200);
    uint16_t head_c3  = lcd_st7789_rgb565(6,  70,  165);
    uint16_t head_c4  = lcd_st7789_rgb565(2,  45,  140);
    uint16_t stem_c   = lcd_st7789_rgb565(210, 225, 255);
    uint16_t flag_c   = lcd_st7789_rgb565(255, 210, 40);
    uint16_t border_c = lcd_st7789_rgb565(30, 35, 60);

    lcd_st7789_fill_rect(0, 0, 239, 239, bg);
    lcd_st7789_fill_rect(0, 0, 239, 2, border_c);
    lcd_st7789_fill_rect(0, 237, 239, 239, border_c);
    lcd_st7789_fill_rect(0, 0, 2, 239, border_c);
    lcd_st7789_fill_rect(237, 0, 239, 239, border_c);

    const struct { uint16_t ys, ye, xs, xe; uint16_t c; } head[] = {
        {137,139,108,126,head_c0},{140,143,104,130,head_c0},
        {144,147,100,134,head_c1},{148,151, 96,138,head_c1},
        {152,156, 92,142,head_c2},{157,162, 90,144,head_c2},
        {163,168, 90,144,head_c2},{169,173, 92,142,head_c3},
        {174,177, 96,138,head_c3},{178,181,100,134,head_c4},
        {182,185,104,130,head_c4},{186,188,108,126,head_c4},
    };
    for (size_t i = 0; i < 12; i++) {
        lcd_st7789_fill_rect(head[i].xs, head[i].ys, head[i].xe, head[i].ye, head[i].c);
    }
    lcd_st7789_fill_rect(138, 52, 142, 180, stem_c);

    const struct { uint16_t ys, ye, xs, xe; uint16_t c; } flag[] = {
        {52,56,142,170,flag_c},{56,60,142,163,flag_c},{60,64,142,156,flag_c},
        {64,68,142,151,flag_c},{68,72,142,147,flag_c},{72,80,142,144,flag_c},
        {80,88,142,143,flag_c},
    };
    for (size_t i = 0; i < 7; i++) {
        lcd_st7789_fill_rect(flag[i].xs, flag[i].ys, flag[i].xe, flag[i].ye, flag[i].c);
    }

    lcd_st7789_fill_rect(8, 222, 231, 223, g_border);
    uint16_t dc[] = {
        lcd_st7789_rgb565(220,60,50), lcd_st7789_rgb565(230,140,30),
        lcd_st7789_rgb565(210,210,20), lcd_st7789_rgb565(50,200,60),
        lcd_st7789_rgb565(40,160,240), lcd_st7789_rgb565(160,80,220),
    };
    int dx[] = {32,68,104,140,176,212};
    for (int i = 0; i < 6; i++) {
        lcd_st7789_fill_rect(dx[i], 224, dx[i] + 8, 232, dc[i]);
    }
    lcd_st7789_flush();
}

void lcd_ui_update(const fft_result_t *fft, const tuner_result_t *tuner, float rms, const char *ip)
{
    set_color(&g_bg,     10, 12, 28);
    set_color(&g_white,  210, 225, 255);
    set_color(&g_gold,   255, 210, 40);
    set_color(&g_green,  50, 220, 60);
    set_color(&g_red,    255, 50, 50);
    set_color(&g_cyan,   40, 180, 210);
    set_color(&g_border, 30, 35, 60);
    set_color(&g_gray,   60, 65, 90);
    set_color(&g_dark,   18, 22, 40);

    lcd_st7789_fill_rect(0, 0, 239, 239, g_bg);

    draw_spectrum(fft->magnitude, fft->magnitude_len);
    draw_axis_labels();

    int info_y = SPECT_Y + SPECT_H + 22;
    draw_freq(tuner->measured_hz, info_y, g_white);

    int cent_y = info_y + 22;
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "%+.1f", (double)tuner->cents);
        uint16_t cc = fabsf(tuner->cents) < 3.0f ? g_green :
                      fabsf(tuner->cents) < 10.0f ? g_gold : g_red;
        int sx = (240 - (int)strlen(buf) * 7) / 2;
        for (int i = 0; buf[i]; i++) {
            draw_digit(sx + i * 7, cent_y, buf[i], cc, 1);
        }
    }

    if (ip && ip[0]) {
        int ix = 8, iy = cent_y + 12;
        for (const char *c = ip; *c; c++) {
            draw_char_3x5(ix, iy, *c, g_gray);
            ix += (*c == '.') ? 3 : 6;
        }
    }

    lcd_st7789_fill_rect(SPECT_X, 237, SPECT_X + SPECT_W, 239, g_border);
    uint16_t dc[] = {
        lcd_st7789_rgb565(220,60,50), lcd_st7789_rgb565(230,140,30),
        lcd_st7789_rgb565(210,210,20), lcd_st7789_rgb565(50,200,60),
        lcd_st7789_rgb565(40,160,240), lcd_st7789_rgb565(160,80,220),
    };
    int dx[] = {32,68,104,140,176,212};
    for (int i = 0; i < 6; i++) {
        if (i == tuner->string_index) {
            lcd_st7789_fill_rect(dx[i] - 3, 230, dx[i] + 11, 239, g_gold);
        }
        lcd_st7789_fill_rect(dx[i], 233, dx[i] + 8, 238, dc[i]);
    }

    lcd_st7789_flush();
}
