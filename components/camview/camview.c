#include "camview.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char FONT_CHARS[] = " %-./0123456789:ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const uint8_t FONT[][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00},
    {0x23, 0x13, 0x08, 0x64, 0x62},
    {0x08, 0x08, 0x08, 0x08, 0x08},
    {0x00, 0x60, 0x60, 0x00, 0x00},
    {0x20, 0x10, 0x08, 0x04, 0x02},
    {0x3E, 0x51, 0x49, 0x45, 0x3E},
    {0x00, 0x42, 0x7F, 0x40, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4B, 0x31},
    {0x18, 0x14, 0x12, 0x7F, 0x10},
    {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3C, 0x4A, 0x49, 0x49, 0x30},
    {0x01, 0x71, 0x09, 0x05, 0x03},
    {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1E},
    {0x00, 0x36, 0x36, 0x00, 0x00},
    {0x7E, 0x11, 0x11, 0x11, 0x7E},
    {0x7F, 0x49, 0x49, 0x49, 0x36},
    {0x3E, 0x41, 0x41, 0x41, 0x22},
    {0x7F, 0x41, 0x41, 0x22, 0x1C},
    {0x7F, 0x49, 0x49, 0x49, 0x41},
    {0x7F, 0x09, 0x09, 0x09, 0x01},
    {0x3E, 0x41, 0x49, 0x49, 0x7A},
    {0x7F, 0x08, 0x08, 0x08, 0x7F},
    {0x00, 0x41, 0x7F, 0x41, 0x00},
    {0x20, 0x40, 0x41, 0x3F, 0x01},
    {0x7F, 0x08, 0x14, 0x22, 0x41},
    {0x7F, 0x40, 0x40, 0x40, 0x40},
    {0x7F, 0x02, 0x0C, 0x02, 0x7F},
    {0x7F, 0x04, 0x08, 0x10, 0x7F},
    {0x3E, 0x41, 0x41, 0x41, 0x3E},
    {0x7F, 0x09, 0x09, 0x09, 0x06},
    {0x3E, 0x41, 0x51, 0x21, 0x5E},
    {0x7F, 0x09, 0x19, 0x29, 0x46},
    {0x46, 0x49, 0x49, 0x49, 0x31},
    {0x01, 0x01, 0x7F, 0x01, 0x01},
    {0x3F, 0x40, 0x40, 0x40, 0x3F},
    {0x1F, 0x20, 0x40, 0x20, 0x1F},
    {0x3F, 0x40, 0x38, 0x40, 0x3F},
    {0x63, 0x14, 0x08, 0x14, 0x63},
    {0x07, 0x08, 0x70, 0x08, 0x07},
    {0x61, 0x51, 0x49, 0x45, 0x43},
};

static const uint8_t *glyph(char c)
{
    c = (char)toupper((unsigned char)c);
    const char *p = c ? strchr(FONT_CHARS, c) : NULL;
    return FONT[p ? p - FONT_CHARS : 0];
}

int camview_text_width(const char *s, int scale)
{
    const int n = (int)strlen(s);
    return n ? (n * 6 - 1) * scale : 0;
}

void camview_text(uint16_t *buf, int stride, int buf_w, int buf_h, int x, int y, const char *s,
                  int scale, uint16_t color)
{
    for (; *s; s++, x += 6 * scale) {
        const uint8_t *g = glyph(*s);
        for (int col = 0; col < 5; col++) {
            for (int row = 0; row < 7; row++) {
                if (!(g[col] >> row & 1)) continue;
                for (int dy = 0; dy < scale; dy++) {
                    const int py = y + row * scale + dy;
                    if (py < 0 || py >= buf_h) continue;
                    for (int dx = 0; dx < scale; dx++) {
                        const int px = x + col * scale + dx;
                        if (px >= 0 && px < buf_w) buf[py * stride + px] = color;
                    }
                }
            }
        }
    }
}

int camview_rssi_bars(int rssi)
{
    if (rssi >= -55) return 4;
    if (rssi >= -65) return 3;
    if (rssi >= -75) return 2;
    if (rssi >= -85) return 1;
    return 0;
}

camview_level_t camview_bat_level(int pct)
{
    return pct > 40 ? CAMVIEW_GOOD : pct > 15 ? CAMVIEW_WARN : CAMVIEW_BAD;
}

int camview_rssi_percent(int rssi)
{
    const int pct = 2 * (rssi + 100);
    return pct < 0 ? 0 : pct > 100 ? 100 : pct;
}

camview_level_t camview_rssi_level(int rssi)
{
    const int b = camview_rssi_bars(rssi);
    return b >= 3 ? CAMVIEW_GOOD : b >= 2 ? CAMVIEW_WARN : CAMVIEW_BAD;
}

static uint16_t level_color(const camview_palette_t *p, camview_level_t l)
{
    return l == CAMVIEW_GOOD ? p->good : l == CAMVIEW_WARN ? p->warn : p->bad;
}

static void fill_rect(uint16_t *buf, int w, int h, int x, int y, int rw, int rh, uint16_t c)
{
    for (int yy = y < 0 ? 0 : y; yy < y + rh && yy < h; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + rw && xx < w; xx++) buf[yy * w + xx] = c;
}

void camview_infobar(uint16_t *buf, int w, int h, const camview_info_t *in, const camview_palette_t *p)
{
    enum { S = 2 };
    const int ty = (h - 7 * S) / 2;
    char s[32];
    fill_rect(buf, w, h, 0, 0, w, h, p->bg);
    fill_rect(buf, w, h, 0, 0, w, 1, p->dim);

    int x = 6;
    camview_text(buf, w, w, h, x, ty, "BAT", S, p->dim);
    x += camview_text_width("BAT ", S);
    if (in->bat_ok) {
        snprintf(s, sizeof s, "%d%%", in->bat_pct);
        camview_text(buf, w, w, h, x, ty, s, S, level_color(p, camview_bat_level(in->bat_pct)));
        x += camview_text_width(s, S) + 6 * S;
        snprintf(s, sizeof s, "%d.%02dV", in->bat_mv / 1000, (in->bat_mv % 1000) / 10);
        camview_text(buf, w, w, h, x, ty, s, S, p->fg);
    } else {
        camview_text(buf, w, w, h, x, ty, "--", S, p->dim);
    }

    x = w / 2 - 40;
    const int bars = in->wifi_ok ? camview_rssi_bars(in->rssi) : 0;
    const uint16_t bc = in->wifi_ok ? level_color(p, camview_rssi_level(in->rssi)) : p->bad;
    for (int i = 0; i < 4; i++) {
        const int bh = 4 + i * 3;
        fill_rect(buf, w, h, x + i * 5, ty + 7 * S - bh, 3, bh, i < bars ? bc : p->dim);
    }
    x += 26;
    if (in->wifi_ok) snprintf(s, sizeof s, "%d%%", camview_rssi_percent(in->rssi));
    else snprintf(s, sizeof s, "NO WIFI");
    camview_text(buf, w, w, h, x, ty, s, S, in->wifi_ok ? p->fg : p->bad);

    if (in->stream_ok) snprintf(s, sizeof s, "%d.%d FPS", in->fps_x10 / 10, in->fps_x10 % 10);
    else snprintf(s, sizeof s, "NO VIDEO");
    const int fx = w - 6 - camview_text_width("NO VIDEO", S);
    camview_text(buf, w, w, h, w - 6 - camview_text_width(s, S), ty, s, S, in->stream_ok ? p->fg : p->warn);
    int px = fx;
    if (in->screens > CAMVIEW_MAX_DOTS) {
        snprintf(s, sizeof s, "%d/%d", in->screen + 1, in->screens);
        px = fx - 10 - camview_text_width(s, 1);
        camview_text(buf, w, w, h, px, (h - 7) / 2, s, 1, p->fg);
    } else if (in->screens > 1) {
        px = fx - 14 - (in->screens - 1) * 10;
        for (int i = 0; i < in->screens; i++)
            fill_rect(buf, w, h, px + i * 10, h / 2 - 2, 5, 5, i == in->screen ? p->fg : p->dim);
    }

    if (in->sound != CAMVIEW_SOUND_NONE) {
        const bool muted = in->sound == CAMVIEW_SOUND_MUTED;
        const uint16_t c = muted ? p->bad : p->fg;
        const int sx = px - 20, cy = h / 2;
        fill_rect(buf, w, h, sx, cy - 2, 3, 5, c);
        for (int i = 0; i < 4; i++) fill_rect(buf, w, h, sx + 3 + i, cy - 2 - i, 1, 5 + 2 * i, c);
        if (muted)
            for (int i = 0; i < 9; i++) fill_rect(buf, w, h, sx - 1 + i, cy - 4 + i, 2, 1, p->fg);
    }
}
int camview_fit_scaled(int img_w, int img_h, int scr_w, int scr_h, camview_fit_t *out)
{
    if (img_w <= 0 || img_h <= 0 || scr_w <= 0 || scr_h <= 0) return -1;
    int w = scr_w, h = (int)((long)img_h * scr_w / img_w);
    if (h > scr_h) {
        h = scr_h;
        w = (int)((long)img_w * scr_h / img_h);
    }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    out->shift = 0;
    out->w = w;
    out->h = h;
    out->x = (scr_w - w) / 2;
    out->y = (scr_h - h) / 2;
    return 0;
}

#define CLAMP_OFF 384
static int16_t s_ty[256], s_trv[256], s_tgu[256], s_tgv[256], s_tbu[256];
static uint16_t s_cr[1024], s_cg[1024], s_cb[1024];
static bool s_tab_ok;

static uint16_t swap16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

static void yuv_tables(void)
{
    for (int i = 0; i < 256; i++) {
        s_ty[i] = (int16_t)(((i - 16) * 298 + 128) >> 8);
        s_trv[i] = (int16_t)((409 * (i - 128)) >> 8);
        s_tgu[i] = (int16_t)((-100 * (i - 128)) >> 8);
        s_tgv[i] = (int16_t)((-208 * (i - 128)) >> 8);
        s_tbu[i] = (int16_t)((516 * (i - 128)) >> 8);
    }
    for (int i = 0; i < 1024; i++) {
        const int v = i - CLAMP_OFF, c = v < 0 ? 0 : v > 255 ? 255 : v;
        s_cr[i] = swap16((uint16_t)((c & 0xF8) << 8));
        s_cg[i] = swap16((uint16_t)((c & 0xFC) << 3));
        s_cb[i] = swap16((uint16_t)(c >> 3));
    }
    s_tab_ok = true;
}

void camview_yuv420_to_rgb565_rows(const uint8_t *py, const uint8_t *pu, const uint8_t *pv, int stride, int cstride,
                                   int src_w, int src_h, uint16_t *dst, int dst_w, int dst_h, int row0, int nrows)
{
    if (!s_tab_ok) yuv_tables();
    enum { MAXW = 1024 };
    static uint16_t xs[MAXW], xc[MAXW];
    static int last_sw, last_dw;
    if (dst_w > MAXW) dst_w = MAXW;
    if (src_w != last_sw || dst_w != last_dw) {
        const uint32_t sx = (uint32_t)(((uint64_t)src_w << 16) / (uint32_t)dst_w);
        uint32_t fx = sx / 2;
        for (int x = 0; x < dst_w; x++, fx += sx) {
            xs[x] = (uint16_t)(fx >> 16);
            xc[x] = (uint16_t)(xs[x] / 2);
        }
        last_sw = src_w;
        last_dw = dst_w;
    }
    const uint32_t sy = (uint32_t)(((uint64_t)src_h << 16) / (uint32_t)dst_h);
    for (int y = row0; y < row0 + nrows && y < dst_h; y++) {
        const int yy = (int)(((uint32_t)y * sy + sy / 2) >> 16);
        const uint8_t *ry = py + (size_t)yy * stride;
        const uint8_t *ru = pu + (size_t)(yy / 2) * cstride, *rv = pv + (size_t)(yy / 2) * cstride;
        uint16_t *o = dst + (size_t)(y - row0) * dst_w;
        for (int x = 0; x < dst_w; x++) {
            const int l = s_ty[ry[xs[x]]] + CLAMP_OFF, u = ru[xc[x]], v = rv[xc[x]];
            o[x] = (uint16_t)(s_cr[l + s_trv[v]] | s_cg[l + s_tgu[u] + s_tgv[v]] | s_cb[l + s_tbu[u]]);
        }
    }
}

void camview_yuv420_to_rgb565(const uint8_t *py, const uint8_t *pu, const uint8_t *pv, int stride, int cstride,
                              int src_w, int src_h, uint16_t *dst, int dst_w, int dst_h)
{
    camview_yuv420_to_rgb565_rows(py, pu, pv, stride, cstride, src_w, src_h, dst, dst_w, dst_h, 0, dst_h);
}

int camview_swipe_feed(camview_swipe_t *s, bool down, int x, int y, uint32_t ms)
{
    if (down) {
        if (!s->down) {
            s->down = true;
            s->held = s->moved = false;
            s->x0 = x;
            s->y0 = y;
            s->t0 = ms;
        }
        s->x = x;
        s->y = y;
        const int mx = x - s->x0, my = y - s->y0;
        if (mx * mx + my * my > 30 * 30) s->moved = true;
        if (!s->held && !s->moved && ms - s->t0 >= CAMVIEW_HOLD_MS) {
            s->held = true;
            return CAMVIEW_HOLD;
        }
        return 0;
    }
    if (!s->down) return 0;
    s->down = false;
    if (s->held) return 0;
    if (!s->moved && ms - s->t0 < 500) return CAMVIEW_TAP;
    const int dx = s->x - s->x0, dy = s->y - s->y0;
    const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    if (adx < 80 || adx < 2 * ady || ms - s->t0 > 1000) return 0;
    return dx > 0 ? 1 : -1;
}

int camview_key_feed(camview_key_t *k, bool pressed, uint32_t ms)
{
    if (pressed) {
        if (!k->down) {
            k->down = true;
            k->t0 = ms;
        }
        return 0;
    }
    if (!k->down) return 0;
    k->down = false;
    return ms - k->t0 >= 50 ? 1 : 0;
}
