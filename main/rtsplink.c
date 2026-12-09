#include "rtsplink.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "h264dec.h"
#include "rtspc.h"
#include "camview.h"
#include "lcd.h"
#include "net.h"
#include "view.h"
#include "audio.h"

static const char *TAG = "rtsplink";

#define RX_CAP      (96 * 1024)
#define AU_CAP      (192 * 1024)
#define NBUF        1
#define SDP_CAP     4096
#define STATS_US    (10 * 1000000LL)
#define MAX_DEC_ERR 30
#define MAX_LAG_MS  1000

typedef struct {
    int s;
    rtsp_url_t u;
    int cseq;
    rtsp_resp_t challenge;
    bool auth;
    char session[64];
    size_t rx_len;
} sess_t;

static uint8_t *s_rx, *s_au;
static char *s_sdp;

static int send_request(sess_t *ss, const char *method, const char *uri, const char *extra)
{
    char auth[512] = "", sess[96] = "", req[1024];
    if (ss->auth) rtsp_auth_header(auth, sizeof auth, &ss->u, &ss->challenge, method, uri);
    if (ss->session[0]) snprintf(sess, sizeof sess, "Session: %s\r\n", ss->session);
    const int n = snprintf(req, sizeof req, "%s %s RTSP/1.0\r\nCSeq: %d\r\nUser-Agent: ESPDisplay\r\n%s%s%s\r\n",
                           method, uri, ++ss->cseq, auth, sess, extra ? extra : "");
    if (n <= 0 || n >= (int)sizeof req) return -1;
    return send(ss->s, req, (size_t)n, 0) == n ? 0 : -1;
}

static int request(sess_t *ss, const char *method, const char *uri, const char *extra, rtsp_resp_t *r)
{
    for (int attempt = 0; attempt < 2; attempt++) {
        if (send_request(ss, method, uri, extra) != 0) return -1;
        int k;
        while ((k = rtsp_parse_response((const char *)s_rx, ss->rx_len, r)) == 0) {
            if (ss->rx_len >= RX_CAP || view_should_stop()) return -1;
            const int n = recv(ss->s, s_rx + ss->rx_len, RX_CAP - ss->rx_len, 0);
            if (n <= 0) return -1;
            ss->rx_len += (size_t)n;
        }
        if (k < 0) return -1;
        const size_t body = r->content_len < SDP_CAP - 1 ? r->content_len : SDP_CAP - 1;
        memcpy(s_sdp, s_rx + r->header_len, body);
        s_sdp[body] = '\0';
        memmove(s_rx, s_rx + k, ss->rx_len - (size_t)k);
        ss->rx_len -= (size_t)k;
        if (r->status == 401 && !ss->auth && ss->u.user[0] && (r->auth_digest || r->auth_basic)) {
            ss->challenge = *r;
            ss->auth = true;
            continue;
        }
        return 0;
    }
    return 0;
}

static int connect_server(const rtsp_url_t *u)
{
    char port[8];
    snprintf(port, sizeof port, "%d", u->port);
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
    if (getaddrinfo(u->host, port, &hints, &res) != 0 || !res) return -1;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s >= 0) {
        view_set_socket(s);
        if (view_should_stop() || connect(s, res->ai_addr, res->ai_addrlen) != 0) {
            view_set_socket(-1);
            close(s);
            s = -1;
        }
    }
    freeaddrinfo(res);
    if (s < 0) return -1;
    struct timeval tv = { .tv_sec = 5 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    return s;
}

typedef struct {
    uint8_t *buf;
    size_t cap;
    int w, h;
    volatile bool busy;
} yuvbuf_t;

static yuvbuf_t s_yb[NBUF];
static QueueHandle_t s_draw_q;
static volatile int64_t s_draw_us;
static volatile uint32_t s_drawn;

typedef struct {
    const yuvbuf_t *b;
    camview_fit_t fit;
} draw_ctx_t;

static void fill_rows(uint16_t *dst, int row0, int n, void *ctx)
{
    const draw_ctx_t *c = ctx;
    const int w = c->b->w, h = c->b->h;
    const uint8_t *y = c->b->buf, *u = y + (size_t)w * h, *v = u + (size_t)(w / 2) * (h / 2);
    camview_yuv420_to_rgb565_rows(y, u, v, w, w / 2, w, h, dst, c->fit.w, c->fit.h, row0, n);
}

static void draw_task(void *arg)
{
    for (;;) {
        int i;
        xQueueReceive(s_draw_q, &i, portMAX_DELAY);
        yuvbuf_t *b = &s_yb[i];
        draw_ctx_t c = { .b = b };
        if (camview_fit_scaled(b->w, b->h, LCD_W, VIEW_H, &c.fit) == 0) {
            const int64_t t0 = esp_timer_get_time();
            if (view_frame_changed(c.fit.w, c.fit.h)) printf("RTSP_FRAME_OK %dx%d -> %dx%d\n", b->w, b->h, c.fit.w, c.fit.h);
            lcd_draw_rows(c.fit.x, c.fit.y, c.fit.w, c.fit.h, fill_rows, &c);
            s_draw_us += esp_timer_get_time() - t0;
            s_drawn++;
            view_frame_shown();
        }
        b->busy = false;
    }
}

static bool hand_over(const h264dec_pic_t *pic)
{
    yuvbuf_t *b = NULL;
    for (int i = 0; i < NBUF && !b; i++)
        if (!s_yb[i].busy) b = &s_yb[i];
    if (!b) return false;
    const size_t need = (size_t)pic->w * pic->h * 3 / 2;
    if (need > b->cap) {
        heap_caps_free(b->buf);
        b->buf = heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
        b->cap = b->buf ? need : 0;
        if (!b->buf) {
            static bool told;
            if (told) return false;
            told = true;
            ESP_LOGW(TAG, "YUV buffer of %u bytes missing, PSRAM free %u, largest block %u", (unsigned)need,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
            return false;
        }
    }
    b->w = pic->w;
    b->h = pic->h;
    uint8_t *o = b->buf;
    for (int r = 0; r < pic->h; r++, o += pic->w) memcpy(o, pic->y + (size_t)r * pic->y_stride, (size_t)pic->w);
    for (int r = 0; r < pic->h / 2; r++, o += pic->w / 2) memcpy(o, pic->u + (size_t)r * pic->c_stride, (size_t)pic->w / 2);
    for (int r = 0; r < pic->h / 2; r++, o += pic->w / 2) memcpy(o, pic->v + (size_t)r * pic->c_stride, (size_t)pic->w / 2);
    b->busy = true;
    const int i = (int)(b - s_yb);
    xQueueSend(s_draw_q, &i, portMAX_DELAY);
    return true;
}

static void wait_draw_idle(void)
{
    for (int i = 0; i < NBUF; i++)
        while (s_yb[i].busy) vTaskDelay(pdMS_TO_TICKS(5));
}

typedef struct {
    h264dec_t *dec;
    uint32_t pictures, not_shown, errors, errors_in_row;
    int64_t dec_us, copy_us;
    uint32_t audio_samples;
} decoder_t;

static void decode(decoder_t *d, const uint8_t *buf, size_t len)
{
    h264dec_pic_t pic;
    const int64_t t0 = esp_timer_get_time();
    const int r = h264dec_decode(d->dec, buf, len, &pic);
    const int64_t t1 = esp_timer_get_time();
    d->dec_us += t1 - t0;
    if (r < 0) {
        d->errors++;
        d->errors_in_row++;
    }
    if (r == 1) {
        d->errors_in_row = 0;
        d->pictures++;
        if (!hand_over(&pic)) d->not_shown++;
        d->copy_us += esp_timer_get_time() - t1;
    }
}

static void session(const rtsp_url_t *url)
{
    sess_t ss = { .u = *url };
    rtsp_resp_t r;
    rtsp_sdp_t sdp;
    char extra[192];
    decoder_t d = { 0 };

    ss.s = connect_server(&ss.u);
    if (ss.s < 0) {
        view_status("SERVER NOT RESPONDING", ss.u.host);
        view_sleep(2000);
        return;
    }
    if (request(&ss, "DESCRIBE", ss.u.url, "Accept: application/sdp\r\n", &r) != 0 || r.status != 200) {
        ESP_LOGW(TAG, "DESCRIBE: HTTP %d", r.status);
        view_status(r.status == 401 ? "LOGIN REJECTED" : "RTSP ERROR AT DESCRIBE",
                    r.status == 401 ? "CHECK USER/PASSWORD IN URL" : ss.u.host);
        goto out;
    }
    const char *base = r.content_base[0] ? r.content_base : ss.u.url;
    char play_uri[256];
    strlcpy(play_uri, base, sizeof play_uri);
    if (rtsp_parse_sdp(s_sdp, strlen(s_sdp), base, &sdp) != 0 || !sdp.h264) {
        ESP_LOGW(TAG, "no H.264 video in SDP:\n%s", s_sdp);
        view_status("NO H.264 VIDEO", "E.G. H.265: CHANGE IT IN THE CAMERA");
        goto out;
    }
    if (request(&ss, "SETUP", sdp.control, "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n", &r) != 0 ||
        r.status != 200 || !r.session[0]) {
        ESP_LOGW(TAG, "SETUP: HTTP %d", r.status);
        view_status("RTSP ERROR AT SETUP", "NO RTP OVER TCP");
        goto out;
    }
    strlcpy(ss.session, r.session, sizeof ss.session);
    const int keepalive_s = r.timeout_s > 10 ? r.timeout_s / 2 : 5;
    bool sound = false;
    if (sdp.a_codec != RTSP_AUDIO_NONE) {
        sound = request(&ss, "SETUP", sdp.a_control, "Transport: RTP/AVP/TCP;unicast;interleaved=2-3\r\n", &r) == 0 &&
                r.status == 200;
        if (!sound) ESP_LOGW(TAG, "SETUP audio: HTTP %d, continuing without audio", r.status);
    }
    if (sound) sound = audio_open(sdp.a_rate);
    snprintf(extra, sizeof extra, "Range: npt=0.000-\r\n");
    if (request(&ss, "PLAY", play_uri, extra, &r) != 0 || r.status != 200) {
        ESP_LOGW(TAG, "PLAY: HTTP %d", r.status);
        view_status("RTSP ERROR AT PLAY", ss.u.host);
        goto out;
    }
    printf("RTSP_PLAY_OK pt=%d params=%u audio=%d\n", sdp.payload_type, (unsigned)sdp.params_len, sound);

    d.dec = h264dec_new();
    if (!d.dec) {
        view_status("H.264 DECODER MISSING", "OUT OF MEMORY?");
        goto out;
    }

    h264_depay_t dp;
    h264_depay_init(&dp, s_au, AU_CAP, sdp.payload_type);
    bool seen_idr = false;
    uint32_t skipped = 0, last_pics = 0, last_drawn = s_drawn;
    rtsp_lag_t lag;
    rtsp_lag_init(&lag, MAX_LAG_MS);
    int64_t now = esp_timer_get_time(), next_ka = now + keepalive_s * 1000000LL, last_log = now;
    view_status("WAITING FOR VIDEO", "FIRST KEYFRAME");
    while (!view_should_stop()) {
        size_t pos = 0;
        for (;;) {
            int ch;
            size_t off, plen;
            const int k = rtsp_interleaved_next(s_rx + pos, ss.rx_len - pos, &ch, &off, &plen);
            if (k < 0) {
                ESP_LOGW(TAG, "stream corrupted");
                goto out;
            }
            if (k == 0) break;
            if (ch == 2 && sound) {
                static int16_t pcm[2048];
                size_t aoff, alen;
                if (rtsp_rtp_payload(s_rx + pos + off, plen, &aoff, &alen, NULL, NULL) == sdp.a_payload_type) {
                    if (alen > sizeof pcm / sizeof pcm[0]) alen = sizeof pcm / sizeof pcm[0];
                    rtsp_g711_decode(sdp.a_codec, s_rx + pos + off + aoff, alen, pcm);
                    audio_push(pcm, alen);
                    d.audio_samples += alen;
                }
            }
            h264_au_t au;
            if (ch == 0 && h264_depay_push(&dp, s_rx + pos + off, plen, &au) == 1) {
                if (!seen_idr && !au.idr) {
                    skipped++;
                } else if (rtsp_lag_admit(&lag, au.ts, au.idr, esp_timer_get_time())) {
                    seen_idr = true;
                    if (au.idr && !au.sps && sdp.params_len) decode(&d, sdp.params, sdp.params_len);
                    decode(&d, s_au, au.len);
                }
            }
            pos += (size_t)k;
        }
        memmove(s_rx, s_rx + pos, ss.rx_len - pos);
        ss.rx_len -= pos;
        if (d.errors_in_row >= MAX_DEC_ERR && !d.pictures) {
            view_status("H.264 NOT DECODABLE", "CHECK THE CAMERA STREAM");
            ESP_LOGW(TAG, "decoder rejects the stream");
            view_sleep(5000);
            goto out;
        }
        const int n = recv(ss.s, s_rx + ss.rx_len, RX_CAP - ss.rx_len, 0);
        if (n <= 0) break;
        ss.rx_len += (size_t)n;

        now = esp_timer_get_time();
        if (now >= next_ka) {
            send_request(&ss, "OPTIONS", play_uri, NULL);
            next_ka = now + keepalive_s * 1000000LL;
        }
        view_bar_tick(false);
        if (now - last_log >= STATS_US) {
            const uint32_t f = d.pictures - last_pics, shown = s_drawn - last_drawn;
            ESP_LOGI(TAG, "decoded %.1f fps (%lld ms, copy %lld ms), shown %.1f fps (%lld ms), lag %d ms, "
                     "%lu errors, %lu dropped, %lu not shown, %lu skipped, audio %lu Hz",
                     f * 1e6 / (now - last_log), f ? d.dec_us / f / 1000 : 0, f ? d.copy_us / f / 1000 : 0,
                     shown * 1e6 / (now - last_log), shown ? s_draw_us / shown / 1000 : 0, lag.lag_ms,
                     (unsigned long)d.errors, (unsigned long)dp.dropped, (unsigned long)d.not_shown,
                     (unsigned long)(lag.skipped + skipped),
                     (unsigned long)(d.audio_samples * 1000000ULL / (uint64_t)(now - last_log)));
            d.audio_samples = 0;
            last_log = now;
            last_pics = d.pictures;
            last_drawn = s_drawn;
            d.dec_us = d.copy_us = 0;
            s_draw_us = 0;
        }
    }
    if (!view_should_stop()) send_request(&ss, "TEARDOWN", play_uri, NULL);
out:
    audio_close();
    if (!d.pictures && !view_should_stop()) view_sleep(4000);
    wait_draw_idle();
    h264dec_free(d.dec);
    view_set_socket(-1);
    close(ss.s);
    view_stream_lost();
    ESP_LOGI(TAG, "RTSP session ended after %lu frames", (unsigned long)d.pictures);
}

int rtsplink_count(void)
{
    const int n = rtsp_url_list_count(CONFIG_RTSP_URLS);
    return n ? n : 1;
}

void rtsplink_run(int idx)
{
    static char cfg_url[512];
    rtsp_url_t url;
    if (rtsp_url_list_get(CONFIG_RTSP_URLS, idx, cfg_url, sizeof cfg_url) != 0 || !CONFIG_HOME_SSID[0]) {
        view_status("RTSP NOT CONFIGURED", "SDKCONFIG.LOCAL");
        printf("RTSP_OFF: CONFIG_RTSP_URLS/CONFIG_HOME_SSID missing (sdkconfig.local)\n");
        while (!view_sleep(1000)) view_bar_tick(false);
        return;
    }
    printf("RTSP_SCREEN=%d\n", idx + 1);
    if (rtsp_parse_url(cfg_url, &url) != 0) {
        view_status("INVALID RTSP URL", "RTSP://USER:PASSWORD@HOST/PATH");
        while (!view_sleep(1000)) view_bar_tick(false);
        return;
    }
    if (!s_rx) s_rx = heap_caps_malloc(RX_CAP, MALLOC_CAP_SPIRAM);
    if (!s_au) s_au = heap_caps_malloc(AU_CAP, MALLOC_CAP_SPIRAM);
    if (!s_sdp) s_sdp = heap_caps_malloc(SDP_CAP, MALLOC_CAP_SPIRAM);
    if (!s_draw_q) {
        s_draw_q = xQueueCreate(2, sizeof(int));
        const BaseType_t ok = s_draw_q ? xTaskCreatePinnedToCore(draw_task, "rtspdraw", 4096, NULL, 5, NULL, 0) : pdFAIL;
        ESP_LOGI(TAG, "draw task %s, internal free %u, largest block %u", ok == pdPASS ? "running" : "MISSING",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    }
    if (!s_rx || !s_au || !s_sdp || !s_draw_q) {
        view_status("OUT OF MEMORY", NULL);
        while (!view_sleep(1000)) {}
        return;
    }
    net_use(CONFIG_HOME_SSID, CONFIG_HOME_PASSWORD);
    view_bar_tick(true);
    while (!view_should_stop()) {
        if (!net_has_ip()) {
            view_status("SEARCHING WIFI", CONFIG_HOME_SSID);
            view_bar_tick(false);
            net_wait_ip(500);
            continue;
        }
        view_status("CONNECTING RTSP", url.host);
        view_bar_tick(true);
        session(&url);
        view_sleep(1000);
    }
}
