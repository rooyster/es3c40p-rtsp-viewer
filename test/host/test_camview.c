#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camview.h"

static void test_text(void)
{
    uint16_t b[8 * 20];
    memset(b, 0, sizeof b);
    assert(camview_text_width("AB", 1) == 11);
    assert(camview_text_width("", 2) == 0);
    camview_text(b, 20, 20, 8, 0, 0, "i", 1, 0xFFFF);
    for (int r = 0; r < 7; r++) assert(b[r * 20 + 2] == 0xFFFF);
    assert(b[0 * 20 + 0] == 0 && b[7 * 20 + 2] == 0);
    camview_text(b, 20, 20, 8, 18, 0, "W", 1, 0x1234);
    assert(b[0 * 20 + 18] == 0x1234);
}

static int count(const uint16_t *b, int n, uint16_t c)
{
    int k = 0;
    for (int i = 0; i < n; i++) k += b[i] == c;
    return k;
}

static void test_infobar(void)
{
    assert(camview_rssi_bars(-30) == 4 && camview_rssi_bars(-55) == 4 && camview_rssi_bars(-56) == 3);
    assert(camview_rssi_bars(-75) == 2 && camview_rssi_bars(-85) == 1 && camview_rssi_bars(-90) == 0);
    assert(camview_rssi_percent(-30) == 100 && camview_rssi_percent(-50) == 100);
    assert(camview_rssi_percent(-54) == 92 && camview_rssi_percent(-75) == 50);
    assert(camview_rssi_percent(-100) == 0 && camview_rssi_percent(-110) == 0);
    assert(camview_bat_level(80) == CAMVIEW_GOOD && camview_bat_level(41) == CAMVIEW_GOOD);
    assert(camview_bat_level(40) == CAMVIEW_WARN && camview_bat_level(16) == CAMVIEW_WARN);
    assert(camview_bat_level(15) == CAMVIEW_BAD && camview_bat_level(0) == CAMVIEW_BAD);
    assert(camview_rssi_level(-50) == CAMVIEW_GOOD && camview_rssi_level(-70) == CAMVIEW_WARN);
    assert(camview_rssi_level(-80) == CAMVIEW_BAD);

    enum { W = 480, H = CAMVIEW_BAR_H };
    static uint16_t b[W * H];
    const camview_palette_t pal = { .bg = 1, .fg = 2, .dim = 3, .good = 4, .warn = 5, .bad = 6 };
    camview_info_t in = { .bat_ok = true, .bat_pct = 87, .bat_mv = 4050, .wifi_ok = true, .rssi = -24,
                          .stream_ok = true, .fps_x10 = 196 };
    camview_infobar(b, W, H, &in, &pal);
    assert(count(b, W * H, 4) > 0 && count(b, W * H, 5) == 0 && count(b, W * H, 6) == 0);
    assert(count(b, W * H, 2) > 0 && count(b, W, 3) == W);
    in.screens = 4;
    in.screen = 1;
    in.sound = CAMVIEW_SOUND_ON;
    camview_infobar(b, W, H, &in, &pal);
    assert(count(b, W * H, 6) == 0);
    in.sound = CAMVIEW_SOUND_MUTED;
    camview_infobar(b, W, H, &in, &pal);
    assert(count(b, W * H, 6) > 0);
    in.sound = CAMVIEW_SOUND_NONE;
    static uint16_t b2[W * H];
    in.sound = CAMVIEW_SOUND_ON;
    in.fps_x10 = 96;
    camview_infobar(b, W, H, &in, &pal);
    in.fps_x10 = 196;
    camview_infobar(b2, W, H, &in, &pal);
    for (int y = 0; y < H; y++)
        for (int x = W - 180; x < W - 110; x++) assert(b[y * W + x] == b2[y * W + x]);
    in.sound = CAMVIEW_SOUND_NONE;
    camview_info_t bad = { .bat_ok = true, .bat_pct = 5, .bat_mv = 3450 };
    camview_infobar(b, W, H, &bad, &pal);
    assert(count(b, W * H, 6) > 0 && count(b, W * H, 5) > 0 && count(b, W * H, 4) == 0);
    camview_info_t none = { 0 };
    camview_infobar(b, W, H, &none, &pal);

    camview_info_t one = { .bat_ok = true, .bat_pct = 87, .bat_mv = 4050, .wifi_ok = false, .sound = CAMVIEW_SOUND_MUTED };
    camview_info_t many = one;
    many.screens = 12;
    many.screen = 10;
    camview_infobar(b, W, H, &one, &pal);
    camview_infobar(b2, W, H, &many, &pal);
    int diff = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (b[y * W + x] != b2[y * W + x]) {
                diff++;
                assert(x > 310);
            }
    assert(diff > 0);
    for (int n = 2; n <= 40; n++) {
        many.screens = n;
        many.screen = n - 1;
        camview_infobar(b2, W, H, &many, &pal);
        for (int y = 0; y < H; y++)
            for (int x = 0; x <= 310; x++) assert(b[y * W + x] == b2[y * W + x]);
    }
}

static void test_video(void)
{
    camview_fit_t f;
    assert(camview_fit_scaled(640, 360, 480, 300, &f) == 0 && f.w == 480 && f.h == 270 && f.x == 0 && f.y == 15);
    assert(camview_fit_scaled(640, 480, 480, 300, &f) == 0 && f.w == 400 && f.h == 300 && f.x == 40 && f.y == 0);
    assert(camview_fit_scaled(320, 180, 480, 300, &f) == 0 && f.w == 480 && f.h == 270);
    assert(camview_fit_scaled(0, 1, 480, 300, &f) == -1);

    const uint8_t py[6 * 2] = { 235, 235, 81, 81, 0, 0, 235, 235, 81, 81, 0, 0 };
    const uint8_t pu[3] = { 128, 90, 0 }, pv[3] = { 128, 240, 0 };
    uint16_t px[8 * 4];
    camview_yuv420_to_rgb565(py, pu, pv, 6, 3, 4, 2, px, 8, 4);
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 8; x++) {
            const uint16_t v = (uint16_t)((px[y * 8 + x] >> 8) | (px[y * 8 + x] << 8));
            const int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
            if (x < 4) assert(r == 31 && g == 63 && b == 31);
            else assert(r >= 30 && g <= 2 && b <= 2);
        }
    }
    uint16_t part[8 * 4];
    camview_yuv420_to_rgb565_rows(py, pu, pv, 6, 3, 4, 2, part, 8, 4, 0, 3);
    camview_yuv420_to_rgb565_rows(py, pu, pv, 6, 3, 4, 2, part + 3 * 8, 8, 4, 3, 1);
    assert(!memcmp(part, px, sizeof px));
    const uint8_t gy[4] = { 126, 126, 126, 126 }, gc[1] = { 128 };
    uint16_t g1;
    camview_yuv420_to_rgb565(gy, gc, gc, 2, 1, 2, 2, &g1, 1, 1);
    const uint16_t gv = (uint16_t)((g1 >> 8) | (g1 << 8));
    assert((gv >> 11) >= 15 && (gv >> 11) <= 16 && ((gv >> 5) & 63) >= 31 && ((gv >> 5) & 63) <= 32);
}

static void test_swipe(void)
{
    camview_swipe_t s = { 0 };
    assert(camview_swipe_feed(&s, true, 400, 150, 0) == 0);
    assert(camview_swipe_feed(&s, true, 250, 160, 100) == 0);
    assert(camview_swipe_feed(&s, true, 100, 170, 200) == 0);
    assert(camview_swipe_feed(&s, false, 0, 0, 220) == -1);
    assert(camview_swipe_feed(&s, false, 0, 0, 230) == 0);
    camview_swipe_feed(&s, true, 50, 100, 1000);
    camview_swipe_feed(&s, true, 200, 120, 1200);
    assert(camview_swipe_feed(&s, false, 0, 0, 1250) == 1);
    camview_swipe_feed(&s, true, 100, 100, 2000);
    camview_swipe_feed(&s, true, 160, 100, 2100);
    assert(camview_swipe_feed(&s, false, 0, 0, 2150) == 0);
    camview_swipe_feed(&s, true, 100, 50, 3000);
    camview_swipe_feed(&s, true, 200, 250, 3100);
    assert(camview_swipe_feed(&s, false, 0, 0, 3150) == 0);
    camview_swipe_feed(&s, true, 100, 100, 4000);
    camview_swipe_feed(&s, true, 300, 100, 5500);
    assert(camview_swipe_feed(&s, false, 0, 0, 5500) == 0);

    assert(camview_swipe_feed(&s, true, 200, 150, 10000) == 0);
    assert(camview_swipe_feed(&s, true, 210, 155, 11000) == 0);
    assert(camview_swipe_feed(&s, true, 205, 160, 11999) == 0);
    assert(camview_swipe_feed(&s, true, 205, 160, 12000) == CAMVIEW_HOLD);
    assert(camview_swipe_feed(&s, true, 205, 160, 12500) == 0);
    assert(camview_swipe_feed(&s, false, 0, 0, 12600) == 0);
    camview_swipe_feed(&s, true, 100, 100, 20000);
    camview_swipe_feed(&s, true, 150, 100, 20200);
    camview_swipe_feed(&s, true, 100, 100, 20400);
    assert(camview_swipe_feed(&s, true, 100, 100, 23000) == 0);
    camview_swipe_feed(&s, false, 0, 0, 23100);
    camview_swipe_feed(&s, true, 400, 150, 30000);
    camview_swipe_feed(&s, true, 100, 150, 30500);
    assert(camview_swipe_feed(&s, false, 0, 0, 30600) == -1);
}

static void test_tap(void)
{
    camview_swipe_t s = { 0 };
    camview_swipe_feed(&s, true, 100, 100, 1000);
    camview_swipe_feed(&s, true, 110, 105, 1200);
    assert(camview_swipe_feed(&s, false, 0, 0, 1300) == CAMVIEW_TAP);
    camview_swipe_feed(&s, true, 100, 100, 2000);
    assert(camview_swipe_feed(&s, false, 0, 0, 2600) == 0);
    camview_swipe_feed(&s, true, 100, 100, 3000);
    camview_swipe_feed(&s, true, 150, 100, 3100);
    assert(camview_swipe_feed(&s, false, 0, 0, 3200) == 0);
}

static void test_key(void)
{
    camview_key_t k = { 0 };
    assert(camview_key_feed(&k, false, 0) == 0);
    assert(camview_key_feed(&k, true, 100) == 0);
    assert(camview_key_feed(&k, true, 120) == 0);
    assert(camview_key_feed(&k, false, 130) == 0);
    assert(camview_key_feed(&k, true, 200) == 0);
    assert(camview_key_feed(&k, true, 400) == 0);
    assert(camview_key_feed(&k, false, 420) == 1);
    assert(camview_key_feed(&k, false, 440) == 0);
}

int main(void)
{
    srand(1);
    test_text();
    test_infobar();
    test_video();
    test_swipe();
    test_key();
    test_tap();
    puts("test_camview OK");
    return 0;
}
