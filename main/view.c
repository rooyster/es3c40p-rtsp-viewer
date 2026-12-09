#include "view.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_ft5x06.h"
#include "board_pins.h"
#include "battery.h"
#include "batt.h"
#include "net.h"
#include "rtsplink.h"
#include "sleep.h"
#include "audio.h"

static const char *TAG = "view";

#define BAR_US (1000000LL)
#define BAT_US (5 * 1000000LL)

static uint16_t *s_canvas, *s_pixels, *s_bar;
static char s_status[64];
static int s_last_w, s_last_h;

static volatile int s_screen, s_req;
static int s_count;
static volatile bool s_stop;
static SemaphoreHandle_t s_sock_mx;
static int s_sock = -1;

static int64_t s_bar_next, s_bat_next;
static uint32_t s_bat_mv;
static bool s_stream_ok;
static int s_fps_x10;
static uint32_t s_fps_frames;
static int64_t s_fps_t0;

uint16_t *view_pixels(void) { return s_pixels; }

void view_status(const char *line1, const char *line2)
{
    char key[64];
    snprintf(key, sizeof key, "%s|%s", line1, line2 ? line2 : "");
    if (strcmp(key, s_status) == 0) return;
    strlcpy(s_status, key, sizeof s_status);
    s_last_w = s_last_h = 0;
    ESP_LOGI(TAG, "Status: %s %s", line1, line2 ? line2 : "");
    const uint16_t bg = lcd_rgb(0, 0, 40), fg = lcd_rgb(255, 255, 255), dim = lcd_rgb(140, 160, 200);
    for (int i = 0; i < LCD_W * VIEW_H; i++) s_canvas[i] = bg;
    char name[24];
    snprintf(name, sizeof name, "RTSP %d", s_screen + 1);
    camview_text(s_canvas, LCD_W, LCD_W, VIEW_H, 8, 8, name, 2, dim);
    camview_text(s_canvas, LCD_W, LCD_W, VIEW_H, (LCD_W - camview_text_width(line1, 3)) / 2, 120, line1, 3, fg);
    if (line2) camview_text(s_canvas, LCD_W, LCD_W, VIEW_H, (LCD_W - camview_text_width(line2, 2)) / 2, 170, line2, 2, dim);
    lcd_blit(0, 0, LCD_W, VIEW_H, s_canvas, LCD_W);
}

void view_invalidate(void)
{
    s_status[0] = '\0';
    s_last_w = s_last_h = 0;
}

bool view_frame_changed(int w, int h)
{
    s_status[0] = '\0';
    if (w == s_last_w && h == s_last_h) return false;
    s_last_w = w;
    s_last_h = h;
    lcd_fill(0, 0, LCD_W, VIEW_H, 0);
    return true;
}

void view_bar_tick(bool force)
{
    const int64_t now = esp_timer_get_time();
    if (!force && now < s_bar_next) return;
    s_bar_next = now + BAR_US;
    if (now >= s_bat_next) {
        s_bat_mv = batt_read_mv();
        s_bat_next = now + BAT_US;
    }
    camview_info_t in = {
        .bat_ok = s_bat_mv > 0, .bat_mv = (int)s_bat_mv, .bat_pct = battery_percent(s_bat_mv),
        .stream_ok = s_stream_ok, .fps_x10 = s_fps_x10, .screen = s_screen, .screens = s_count,
        .sound = !audio_is_open() ? CAMVIEW_SOUND_NONE : audio_muted() ? CAMVIEW_SOUND_MUTED : CAMVIEW_SOUND_ON,
    };
    in.wifi_ok = net_rssi(&in.rssi);
    const camview_palette_t pal = {
        .bg = lcd_rgb(0, 0, 0), .fg = lcd_rgb(255, 255, 255), .dim = lcd_rgb(110, 120, 140),
        .good = lcd_rgb(60, 220, 90), .warn = lcd_rgb(255, 200, 0), .bad = lcd_rgb(255, 60, 60),
    };
    camview_infobar(s_bar, LCD_W, CAMVIEW_BAR_H, &in, &pal);
    lcd_blit(0, VIEW_H, LCD_W, CAMVIEW_BAR_H, s_bar, LCD_W);
}

void view_frame_shown(void)
{
    const int64_t now = esp_timer_get_time();
    if (!s_stream_ok) {
        s_stream_ok = true;
        s_fps_frames = 0;
        s_fps_t0 = now;
    }
    s_fps_frames++;
    if (now - s_fps_t0 >= 1000000LL) {
        s_fps_x10 = (int)(s_fps_frames * 10000000LL / (now - s_fps_t0));
        s_fps_frames = 0;
        s_fps_t0 = now;
    }
}

void view_stream_lost(void)
{
    s_stream_ok = false;
    s_fps_x10 = 0;
}

bool view_should_stop(void) { return s_stop; }

bool view_sleep(int ms)
{
    for (int t = 0; t < ms && !s_stop; t += 50) vTaskDelay(pdMS_TO_TICKS(50));
    return s_stop;
}

void view_set_socket(int s)
{
    xSemaphoreTake(s_sock_mx, portMAX_DELAY);
    s_sock = s;
    xSemaphoreGive(s_sock_mx);
}

static void request_screen(int delta)
{
    s_req = ((s_screen + delta) % s_count + s_count) % s_count;
    s_stop = true;
    xSemaphoreTake(s_sock_mx, portMAX_DELAY);
    if (s_sock >= 0) shutdown(s_sock, SHUT_RDWR);
    xSemaphoreGive(s_sock_mx);
}

static void save_screen(int screen)
{
    nvs_handle_t h;
    if (nvs_open("camview", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_i32(h, "screen", screen);
    nvs_commit(h);
    nvs_close(h);
}

static int load_screen(void)
{
    nvs_handle_t h;
    int32_t v = 0;
    if (nvs_open("camview", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, "screen", &v);
        nvs_close(h);
    }
    return v >= 0 && v < s_count ? (int)v : 0;
}

static void view_task(void *arg)
{
    for (;;) {
        s_stop = false;
        s_screen = s_req;
        printf("VIEW_SCREEN=%d\n", s_screen);
        view_stream_lost();
        view_invalidate();
        rtsplink_run(s_screen);
        view_set_socket(-1);
        save_screen(s_req);
    }
}

static esp_lcd_touch_handle_t s_tp;
static esp_lcd_panel_io_handle_t s_tp_io;

static esp_err_t touch_init(void)
{
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bcfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA, .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bcfg, &bus), TAG, "i2c");
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_i2c_config_t iocfg = ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG();
    iocfg.scl_speed_hz = 400000;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &iocfg, &io), TAG, "touch io");
    s_tp_io = io;
    if (audio_init(bus) != ESP_OK) ESP_LOGW(TAG, "no audio (ES8311)");
    const esp_lcd_touch_config_t tcfg = {
        .x_max = LCD_H_RES_NATIVE, .y_max = LCD_V_RES_NATIVE,
        .rst_gpio_num = PIN_TP_RST, .int_gpio_num = PIN_TP_INT,
        .levels = { .reset = 0, .interrupt = 0 },
        .flags = { .swap_xy = 1, .mirror_x = 1, .mirror_y = 0 },
    };
    return esp_lcd_touch_new_i2c_ft5x06(io, &tcfg, &s_tp);
}

static void touch_task(void *arg)
{
    camview_swipe_t sw = { 0 };
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        esp_lcd_touch_point_data_t pt[1];
        uint8_t n = 0;
        if (esp_lcd_touch_read_data(s_tp) != ESP_OK) continue;
        esp_lcd_touch_get_data(s_tp, pt, &n, 1);
        const int d = camview_swipe_feed(&sw, n > 0, n ? pt[0].x : 0, n ? pt[0].y : 0,
                                         (uint32_t)(esp_timer_get_time() / 1000));
        if (d == CAMVIEW_HOLD) {
            printf("TOUCH_HOLD\n");
            sleep_now();
        }
        if (d == CAMVIEW_TAP && audio_is_open()) {
            audio_set_muted(!audio_muted());
            s_bar_next = 0;
        }
        if ((d == 1 || d == -1) && !s_stop) {
            printf("TOUCH_SWIPE %s\n", d > 0 ? "right" : "left");
            request_screen(d > 0 ? -1 : 1);
        }
    }
}

void view_touch_sleep(void)
{
    if (s_tp_io) esp_lcd_panel_io_tx_param(s_tp_io, 0xA5, (const uint8_t[]){ 0x03 }, 1);
}

esp_err_t view_start(void)
{
    s_canvas = heap_caps_malloc(LCD_W * VIEW_H * 2, MALLOC_CAP_SPIRAM);
    s_pixels = heap_caps_aligned_calloc(16, 1, LCD_W * LCD_H * 2, MALLOC_CAP_SPIRAM);
    s_bar = heap_caps_malloc(LCD_W * CAMVIEW_BAR_H * 2, MALLOC_CAP_SPIRAM);
    s_sock_mx = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_canvas && s_pixels && s_bar && s_sock_mx, ESP_ERR_NO_MEM, TAG, "memory");

    if (batt_init() != ESP_OK) ESP_LOGW(TAG, "battery ADC not available");
    s_bat_mv = batt_read_mv();
    s_bat_next = esp_timer_get_time() + BAT_US;
    printf("BAT_MV=%lu (%u %%)\n", (unsigned long)s_bat_mv, battery_percent(s_bat_mv));

    ESP_RETURN_ON_ERROR(net_start(), TAG, "wifi");
    s_count = rtsplink_count();
    s_req = s_screen = load_screen();

    if (touch_init() == ESP_OK) {
        printf("TOUCH_OK\n");
        xTaskCreatePinnedToCore(touch_task, "touch", 3072, NULL, 4, NULL, 0);
    } else {
        printf("TOUCH_FAIL\n");
    }
    xTaskCreatePinnedToCore(view_task, "view", 16384, NULL, 5, NULL, 1);
    return ESP_OK;
}
