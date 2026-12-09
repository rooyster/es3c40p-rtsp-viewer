#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int shift;
    int w, h;
    int x, y;
} camview_fit_t;

#define CAMVIEW_BAR_H 20
#define CAMVIEW_MAX_DOTS 4

typedef struct {
    bool bat_ok;
    int bat_pct;
    int bat_mv;
    bool wifi_ok;
    int rssi;
    bool stream_ok;
    int fps_x10;
    int screen, screens;
    int sound;
} camview_info_t;

enum { CAMVIEW_SOUND_NONE, CAMVIEW_SOUND_ON, CAMVIEW_SOUND_MUTED };

typedef struct {
    uint16_t bg, fg, dim, good, warn, bad;
} camview_palette_t;

typedef enum { CAMVIEW_GOOD, CAMVIEW_WARN, CAMVIEW_BAD } camview_level_t;

int camview_rssi_bars(int rssi);
int camview_rssi_percent(int rssi);
camview_level_t camview_bat_level(int pct);
camview_level_t camview_rssi_level(int rssi);
void camview_infobar(uint16_t *buf, int w, int h, const camview_info_t *info, const camview_palette_t *pal);

int camview_fit_scaled(int img_w, int img_h, int scr_w, int scr_h, camview_fit_t *out);
void camview_yuv420_to_rgb565(const uint8_t *y, const uint8_t *u, const uint8_t *v, int y_stride, int c_stride,
                              int src_w, int src_h, uint16_t *dst, int dst_w, int dst_h);
void camview_yuv420_to_rgb565_rows(const uint8_t *y, const uint8_t *u, const uint8_t *v, int y_stride, int c_stride,
                                   int src_w, int src_h, uint16_t *dst, int dst_w, int dst_h, int row0, int nrows);

typedef struct {
    bool down, held, moved;
    int x0, y0, x, y;
    uint32_t t0;
} camview_swipe_t;

#define CAMVIEW_HOLD 2
#define CAMVIEW_TAP 3
#define CAMVIEW_HOLD_MS 2000

int camview_swipe_feed(camview_swipe_t *s, bool down, int x, int y, uint32_t ms);

typedef struct {
    bool down;
    uint32_t t0;
} camview_key_t;

int camview_key_feed(camview_key_t *k, bool pressed, uint32_t ms);

int camview_text_width(const char *s, int scale);
void camview_text(uint16_t *buf, int stride, int buf_w, int buf_h, int x, int y, const char *s,
                  int scale, uint16_t color);
