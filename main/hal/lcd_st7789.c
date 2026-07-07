#include "lcd_st7789.h"

#include "esp_lcd_panel_io.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include <string.h>

#define PIN_LCD_SCL GPIO_NUM_9
#define PIN_LCD_SDA GPIO_NUM_10
#define PIN_LCD_RES GPIO_NUM_11
#define PIN_LCD_DC  GPIO_NUM_12
#define PIN_LCD_CS  GPIO_NUM_13
#define PIN_LCD_BLK GPIO_NUM_14

#define LCD_HOST    SPI3_HOST
#define LCD_PCLK_HZ (20 * 1000 * 1000)
//SPI时序  时序规则（Mode 3）：

// 1. 空闲时：CS 高，SCK 高，MOSI 任意
// 2. 开始：CS 拉低，选中从机
//3. 传数据：每个 SCK 周期传 1 位——
//    - 主机在 SCK 下降沿把下一位放到 MOSI 上
//    - 从机在 SCK 上升沿把 MOSI 上的值读走
//  4. 结束：传完 8 位，CS 拉高

static const char *TAG = "LCD";

static esp_lcd_panel_io_handle_t s_io = NULL;
static uint16_t *s_framebuffer = NULL;

static void lcd_send_cmd(uint8_t cmd)
{
    esp_lcd_panel_io_tx_param(s_io, cmd, NULL, 0);
}

static void lcd_send_cmd_data(uint8_t cmd, const uint8_t *data, size_t len)
{
    esp_lcd_panel_io_tx_param(s_io, cmd, data, (int)len);
}

static void lcd_set_window(uint16_t xs, uint16_t ys, uint16_t xe, uint16_t ye)
{
    uint8_t col[4] = { (uint8_t)(xs >> 8), (uint8_t)(xs & 0xFF),
                       (uint8_t)(xe >> 8), (uint8_t)(xe & 0xFF) };
    lcd_send_cmd_data(0x2A, col, 4);

    uint8_t row[4] = { (uint8_t)(ys >> 8), (uint8_t)(ys & 0xFF),
                       (uint8_t)(ye >> 8), (uint8_t)(ye & 0xFF) };
    lcd_send_cmd_data(0x2B, row, 4);
}

esp_err_t lcd_st7789_init(void)
{
    ESP_LOGI(TAG, "Initializing ST7789 LCD");

    gpio_config_t blk_conf = {
        .pin_bit_mask = (1ULL << PIN_LCD_BLK),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&blk_conf);
    gpio_set_level(PIN_LCD_BLK, 1);
    ESP_LOGI(TAG, "Backlight ON");

    gpio_config_t rst_conf = {
        .pin_bit_mask = (1ULL << PIN_LCD_RES),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&rst_conf);
    gpio_set_level(PIN_LCD_RES, 1);
    esp_rom_delay_us(10 * 1000);
    gpio_set_level(PIN_LCD_RES, 0);
    esp_rom_delay_us(10 * 1000);
    gpio_set_level(PIN_LCD_RES, 1);
    esp_rom_delay_us(120 * 1000);
    ESP_LOGI(TAG, "Hardware reset done");

    spi_bus_config_t bus_cfg = {
        .sclk_io_num = PIN_LCD_SCL,
        .mosi_io_num = PIN_LCD_SDA,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t) + 8,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO),
                        TAG, "spi_bus_initialize");

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num = PIN_LCD_DC,
        .cs_gpio_num = PIN_LCD_CS,
        .pclk_hz = LCD_PCLK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 3,
        .trans_queue_depth = 10,
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_cfg, &s_io),
        TAG, "esp_lcd_new_panel_io_spi");

    ESP_LOGI(TAG, "SPI initialized, sending init sequence...");

    lcd_send_cmd(0x01);
    esp_rom_delay_us(150 * 1000);

    lcd_send_cmd(0x11);
    esp_rom_delay_us(120 * 1000);

    {
        const uint8_t data[] = { 0x0C, 0x0C, 0x00, 0x33, 0x33 };
        lcd_send_cmd_data(0xB2, data, 5);
    }

    {
        const uint8_t data[] = { 0x35 };
        lcd_send_cmd_data(0xB7, data, 1);
    }

    {
        const uint8_t data[] = { 0x2C };
        lcd_send_cmd_data(0xBB, data, 1);
    }

    {
        const uint8_t data[] = { 0x2C };
        lcd_send_cmd_data(0xC0, data, 1);
    }

    {
        const uint8_t data[] = { 0x01 };
        lcd_send_cmd_data(0xC2, data, 1);
    }

    {
        const uint8_t data[] = { 0x20 };
        lcd_send_cmd_data(0xC3, data, 1);
    }

    {
        const uint8_t data[] = { 0x20 };
        lcd_send_cmd_data(0xC4, data, 1);
    }

    {
        const uint8_t data[] = { 0x0F };
        lcd_send_cmd_data(0xC6, data, 1);
    }

    {
        const uint8_t data[] = { 0xA4, 0xA1 };
        lcd_send_cmd_data(0xD0, data, 2);
    }

    {
        const uint8_t data[] = {
            0xD0, 0x00, 0x05, 0x0E, 0x15, 0x0D, 0x37,
            0x43, 0x47, 0x09, 0x15, 0x12, 0x16, 0x19
        };
        lcd_send_cmd_data(0xE0, data, 14);
    }

    {
        const uint8_t data[] = {
            0xD0, 0x00, 0x05, 0x0D, 0x0C, 0x06, 0x2D,
            0x44, 0x40, 0x0E, 0x1C, 0x18, 0x16, 0x19
        };
        lcd_send_cmd_data(0xE1, data, 14);
    }

    {
        const uint8_t data = 0x00;
        lcd_send_cmd_data(0x36, &data, 1);
    }

    {
        const uint8_t data = 0x55;
        lcd_send_cmd_data(0x3A, &data, 1);
    }

    lcd_send_cmd(0x20);
    lcd_send_cmd(0x13);
    lcd_send_cmd(0x29);
    esp_rom_delay_us(20 * 1000);

    ESP_LOGI(TAG, "ST7789 init sequence done");

    size_t fb_size = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    s_framebuffer = heap_caps_malloc(fb_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_framebuffer) {
        ESP_LOGE(TAG, "Failed to allocate framebuffer in PSRAM");
        return ESP_ERR_NO_MEM;
    }
    memset(s_framebuffer, 0x00, fb_size);
    ESP_LOGI(TAG, "Framebuffer %ux%u allocated", LCD_WIDTH, LCD_HEIGHT);

    return ESP_OK;
}

void lcd_st7789_fill_rect(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    if (!s_framebuffer) {
        return;
    }
    if (x1 > x2) { uint16_t t = x1; x1 = x2; x2 = t; }
    if (y1 > y2) { uint16_t t = y1; y1 = y2; y2 = t; }
    if (x2 >= LCD_WIDTH)  x2 = LCD_WIDTH - 1;
    if (y2 >= LCD_HEIGHT) y2 = LCD_HEIGHT - 1;

    for (uint16_t y = y1; y <= y2; y++) {
        for (uint16_t x = x1; x <= x2; x++) {
            s_framebuffer[y * LCD_WIDTH + x] = color;
        }
    }
}

void lcd_st7789_flush(void)
{
    if (!s_framebuffer || !s_io) {
        return;
    }

    lcd_set_window(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1);
    size_t fb_size = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    esp_lcd_panel_io_tx_color(s_io, 0x2C, s_framebuffer, fb_size);
}

uint16_t *lcd_st7789_get_fb(void)
{
    return s_framebuffer;
}
