#pragma once
#include <stdint.h>
#include "esp_err.h"

#define LCD_W 480
#define LCD_H 320

esp_err_t lcd_init(void);
void lcd_set_brightness(int percent);
void lcd_blit(int x, int y, int w, int h, const uint16_t *src, int stride);
void lcd_fill(int x, int y, int w, int h, uint16_t color_be);
typedef void (*lcd_fill_rows_fn)(uint16_t *dst, int row0, int n, void *ctx);
void lcd_draw_rows(int x, int y, int w, int h, lcd_fill_rows_fn fill, void *ctx);
void lcd_sleep(int show_ms);

static inline uint16_t lcd_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    const uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return (uint16_t)((c >> 8) | (c << 8));
}
