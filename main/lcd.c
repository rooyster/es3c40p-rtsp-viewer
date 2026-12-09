#include "lcd.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "driver/spi_master.h"
#include "driver/ledc.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st7796.h"
#include "board_pins.h"

static const char *TAG = "lcd";

#define LCD_SPI_HZ   (80 * 1000 * 1000)
#define LCD_SPI_HOST SPI2_HOST
#define STRIP_LINES  32

static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_strip[2];
static int s_next;
static SemaphoreHandle_t s_free;
static SemaphoreHandle_t s_lock;

static const st7796_lcd_init_cmd_t lcd_init_cmds[] = {
    {0xF0, (uint8_t[]){0xC3}, 1, 0},
    {0xF0, (uint8_t[]){0x96}, 1, 0},
    {0xB0, (uint8_t[]){0x80}, 1, 0},
    {0xB6, (uint8_t[]){0x00, 0x02}, 2, 0},
    {0xB5, (uint8_t[]){0x02, 0x03, 0x00, 0x04}, 4, 0},
    {0xB1, (uint8_t[]){0x80, 0x10}, 2, 0},
    {0xB4, (uint8_t[]){0x00}, 1, 0},
    {0xB7, (uint8_t[]){0xC6}, 1, 0},
    {0xC5, (uint8_t[]){0x1C}, 1, 0},
    {0xE4, (uint8_t[]){0x31}, 1, 0},
    {0xE8, (uint8_t[]){0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33}, 8, 0},
    {0xC2, NULL, 0, 0},
    {0xA7, NULL, 0, 0},
    {0xE0, (uint8_t[]){0xF0, 0x09, 0x13, 0x12, 0x12, 0x2B, 0x3C, 0x44, 0x4B, 0x1B, 0x18, 0x17, 0x1D, 0x21}, 14, 0},
    {0xE1, (uint8_t[]){0xF0, 0x09, 0x13, 0x0C, 0x0D, 0x27, 0x3B, 0x44, 0x4D, 0x0B, 0x17, 0x17, 0x1D, 0x21}, 14, 0},
    {0xF0, (uint8_t[]){0x3C}, 1, 0},
    {0xF0, (uint8_t[]){0x69}, 1, 0},
    {0x13, NULL, 0, 0},
};

static bool on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_free, &woken);
    return woken == pdTRUE;
}

void lcd_set_brightness(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (uint32_t)(1023 * percent / 100));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void backlight_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 10000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t);
    ledc_channel_config_t c = {
        .gpio_num = PIN_LCD_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0, .duty = 0, .hpoint = 0,
    };
    ledc_channel_config(&c);
}

static uint16_t *strip_take(void)
{
    xSemaphoreTake(s_free, portMAX_DELAY);
    uint16_t *b = s_strip[s_next];
    s_next ^= 1;
    return b;
}

void lcd_blit(int x, int y, int w, int h, const uint16_t *src, int stride)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int row = 0; row < h; row += STRIP_LINES) {
        const int n = h - row < STRIP_LINES ? h - row : STRIP_LINES;
        uint16_t *b = strip_take();
        for (int i = 0; i < n; i++) memcpy(b + i * w, src + (size_t)(row + i) * stride, (size_t)w * 2);
        esp_lcd_panel_draw_bitmap(s_panel, x, y + row, x + w, y + row + n, b);
    }
    xSemaphoreGive(s_lock);
}

void lcd_draw_rows(int x, int y, int w, int h, lcd_fill_rows_fn fill, void *ctx)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int row = 0; row < h; row += STRIP_LINES) {
        const int n = h - row < STRIP_LINES ? h - row : STRIP_LINES;
        uint16_t *b = strip_take();
        fill(b, row, n, ctx);
        esp_lcd_panel_draw_bitmap(s_panel, x, y + row, x + w, y + row + n, b);
    }
    xSemaphoreGive(s_lock);
}

void lcd_fill(int x, int y, int w, int h, uint16_t color_be)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int row = 0; row < h; row += STRIP_LINES) {
        const int n = h - row < STRIP_LINES ? h - row : STRIP_LINES;
        uint16_t *b = strip_take();
        for (int i = 0; i < w * n; i++) b[i] = color_be;
        esp_lcd_panel_draw_bitmap(s_panel, x, y + row, x + w, y + row + n, b);
    }
    xSemaphoreGive(s_lock);
}

void lcd_sleep(int show_ms)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < 2; i++) xSemaphoreTake(s_free, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(show_ms));
    lcd_set_brightness(0);
    esp_lcd_panel_disp_on_off(s_panel, false);
    esp_lcd_panel_disp_sleep(s_panel, true);
}

esp_err_t lcd_init(void)
{
    backlight_init();
    for (int i = 0; i < 2; i++) {
        s_strip[i] = heap_caps_malloc(LCD_W * STRIP_LINES * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        ESP_RETURN_ON_FALSE(s_strip[i], ESP_ERR_NO_MEM, TAG, "strip");
    }
    s_free = xSemaphoreCreateCounting(2, 2);
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_free && s_lock, ESP_ERR_NO_MEM, TAG, "sem");

    spi_bus_config_t bus = {
        .sclk_io_num = PIN_LCD_SCLK, .mosi_io_num = PIN_LCD_MOSI, .miso_io_num = PIN_LCD_MISO,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = LCD_W * STRIP_LINES * 2,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS, .dc_gpio_num = PIN_LCD_DC, .spi_mode = 0,
        .pclk_hz = LCD_SPI_HZ, .trans_queue_depth = 4, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
        .on_color_trans_done = on_trans_done,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_cfg, &io), TAG, "panel io");

    st7796_vendor_config_t vendor = { .init_cmds = lcd_init_cmds,
                                      .init_cmds_size = sizeof(lcd_init_cmds) / sizeof(lcd_init_cmds[0]) };
    esp_lcd_panel_dev_config_t pcfg = {
        .reset_gpio_num = PIN_LCD_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 16, .vendor_config = &vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7796(io, &pcfg, &s_panel), TAG, "panel");
    esp_lcd_panel_reset(s_panel);
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "panel init");
    esp_lcd_panel_invert_color(s_panel, true);
    esp_lcd_panel_swap_xy(s_panel, true);
    esp_lcd_panel_mirror(s_panel, false, false);
    lcd_fill(0, 0, LCD_W, LCD_H, 0);
    esp_lcd_panel_disp_on_off(s_panel, true);
    lcd_set_brightness(80);
    printf("LCD_OK spi=%dMHz\n", LCD_SPI_HZ / 1000000);
    return ESP_OK;
}
