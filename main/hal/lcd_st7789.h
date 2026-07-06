#pragma once

#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LCD_WIDTH  240
#define LCD_HEIGHT 240

esp_err_t lcd_st7789_init(void);
void lcd_st7789_fill_rect(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color);
void lcd_st7789_flush(void);
uint16_t *lcd_st7789_get_fb(void);

static inline void lcd_st7789_set_pixel(uint16_t x, uint16_t y, uint16_t color)
{
    uint16_t *fb = lcd_st7789_get_fb();
    if (fb && x < LCD_WIDTH && y < LCD_HEIGHT) {
        fb[y * LCD_WIDTH + x] = color;
    }
}

static inline uint16_t lcd_st7789_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | ((uint16_t)(b & 0xF8) >> 3);
}

#ifdef __cplusplus
}
#endif
