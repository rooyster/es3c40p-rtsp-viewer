#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rtspc.h"

static void test_url(void)
{
    rtsp_url_t u;
    assert(rtsp_parse_url("rtsp://admin:p%40ss@192.168.1.10:8554/Streaming/Channels/102", &u) == 0);
    assert(!strcmp(u.user, "admin") && !strcmp(u.pass, "p@ss") && !strcmp(u.host, "192.168.1.10"));
    assert(u.port == 8554 && !strcmp(u.url, "rtsp://192.168.1.10:8554/Streaming/Channels/102"));
    assert(rtsp_parse_url("RTSP://cam.local/live", &u) == 0);
    assert(u.port == 554 && !u.user[0] && !strcmp(u.url, "rtsp://cam.local/live"));
    assert(rtsp_parse_url("rtsp://a:b@c@cam", &u) == 0);
    assert(!strcmp(u.pass, "b@c") && !strcmp(u.host, "cam") && !strcmp(u.url, "rtsp://cam/"));
    assert(rtsp_parse_url("http://cam/x", &u) == -1);
    assert(rtsp_parse_url("rtsp://:554/x", &u) == -1);
    assert(rtsp_parse_url("rtsp://cam:99999/x", &u) == -1);
}

static void test_md5_base64(void)
{
    char h[33];
    rtsp_md5_hex("", 0, h);
    assert(!strcmp(h, "d41d8cd98f00b204e9800998ecf8427e"));
    rtsp_md5_hex("abc", 3, h);
    assert(!strcmp(h, "900150983cd24fb0d6963f7d28e17f72"));
    const char *l = "12345678901234567890123456789012345678901234567890123456789012345678901234567890";
    rtsp_md5_hex(l, strlen(l), h);
    assert(!strcmp(h, "57edf4a22be3c955ac49da2e2107b67a"));

    uint8_t b[16];
    static const uint8_t sps[] = { 0x67, 0x42, 0x00, 0x1e, 0x95, 0xa8, 0x28, 0x0f, 0x64 };
    assert(rtsp_base64_decode("Z0IAHpWoKA9k", 12, b, sizeof b) == 9 && !memcmp(b, sps, 9));
    assert(rtsp_base64_decode("aM48gA==", 8, b, sizeof b) == 4 && b[0] == 0x68 && b[3] == 0x80);
    assert(rtsp_base64_decode("a!", 2, b, sizeof b) == -1);
    assert(rtsp_base64_decode("Z0IAHpWoKA9k", 12, b, 4) == -1);
    char e[16];
    assert(rtsp_base64_encode((const uint8_t *)"user:pass", 9, e, sizeof e) == 12 && !strcmp(e, "dXNlcjpwYXNz"));
    assert(rtsp_base64_encode((const uint8_t *)"ab", 2, e, sizeof e) == 4 && !strcmp(e, "YWI="));
}

static void test_response(void)
{
    const char *r401 = "RTSP/1.0 401 Unauthorized\r\nCSeq: 2\r\n"
                       "WWW-Authenticate: Digest realm=\"IP Camera(12345)\", nonce=\"abc123nonce\", stale=\"FALSE\"\r\n"
                       "WWW-Authenticate: Basic realm=\"IP Camera(12345)\"\r\nDate: x\r\n\r\n";
    rtsp_resp_t r;
    assert(rtsp_parse_response(r401, strlen(r401), &r) == (int)strlen(r401));
    assert(r.status == 401 && r.cseq == 2 && r.auth_digest && r.auth_basic);
    assert(!strcmp(r.realm, "IP Camera(12345)") && !strcmp(r.nonce, "abc123nonce"));
    assert(rtsp_parse_response(r401, 40, &r) == 0);
    assert(rtsp_parse_response("RTSP/1", 6, &r) == 0);
    assert(rtsp_parse_response("HTTP/1.1 200 OK\r\n\r\n", 19, &r) == -1);

    const char *ok = "RTSP/1.0 200 OK\r\ncseq: 3\r\nSession:   7AB2F1;timeout=30\r\n"
                     "Content-Base: rtsp://cam/Streaming/Channels/102/\r\nContent-Length: 5\r\n\r\nv=0\r\nREST";
    assert(rtsp_parse_response(ok, strlen(ok) - 4, &r) == (int)strlen(ok) - 4);
    assert(r.status == 200 && r.cseq == 3 && r.content_len == 5 && !strcmp(r.session, "7AB2F1") && r.timeout_s == 30);
    assert(!strcmp(r.content_base, "rtsp://cam/Streaming/Channels/102/"));
    assert(rtsp_parse_response(ok, strlen(ok) - 6, &r) == 0);
}

static void test_auth(void)
{
    rtsp_url_t u;
    rtsp_parse_url("rtsp://admin:p%40ss@192.168.1.10:8554/Streaming/Channels/102", &u);
    rtsp_resp_t ch = { .auth_digest = true, .realm = "IP Camera(12345)", .nonce = "abc123nonce" };
    char a[512];
    assert(rtsp_auth_header(a, sizeof a, &u, &ch, "DESCRIBE", u.url) == 0);
    assert(strstr(a, "Authorization: Digest username=\"admin\"") == a);
    assert(strstr(a, "response=\"6a500e471cd787399b03b871ef2da318\""));
    assert(strstr(a, "uri=\"rtsp://192.168.1.10:8554/Streaming/Channels/102\""));
    rtsp_resp_t basic = { .auth_basic = true };
    rtsp_parse_url("rtsp://user:pass@cam/x", &u);
    assert(rtsp_auth_header(a, sizeof a, &u, &basic, "DESCRIBE", u.url) == 0);
    assert(!strcmp(a, "Authorization: Basic dXNlcjpwYXNz\r\n"));
    rtsp_parse_url("rtsp://cam/x", &u);
    assert(rtsp_auth_header(a, sizeof a, &u, &basic, "DESCRIBE", u.url) == 0 && a[0] == '\0');
}

static void test_sdp(void)
{
    const char *sdp = "v=0\r\no=- 1 1 IN IP4 0.0.0.0\r\ns=Media\r\na=control:*\r\n"
                      "m=video 0 RTP/AVP 96\r\nc=IN IP4 0.0.0.0\r\na=rtpmap:96 H264/90000\r\n"
                      "a=fmtp:96 profile-level-id=420029; packetization-mode=1; sprop-parameter-sets=Z0IAHpWoKA9k,aM48gA==\r\n"
                      "a=control:trackID=1\r\n"
                      "m=audio 0 RTP/AVP 8\r\na=rtpmap:8 PCMA/8000\r\na=control:trackID=2\r\n";
    rtsp_sdp_t s;
    assert(rtsp_parse_sdp(sdp, strlen(sdp), "rtsp://cam/Streaming/Channels/102/", &s) == 0);
    assert(s.payload_type == 96 && s.h264);
    assert(!strcmp(s.control, "rtsp://cam/Streaming/Channels/102/trackID=1"));
    assert(s.params_len == 4 + 9 + 4 + 4);
    assert(!memcmp(s.params, "\0\0\0\1\x67", 5) && !memcmp(s.params + 13, "\0\0\0\1\x68", 5));
    assert(s.a_payload_type == 8 && s.a_codec == RTSP_AUDIO_PCMA && s.a_rate == 8000);
    assert(!strcmp(s.a_control, "rtsp://cam/Streaming/Channels/102/trackID=2"));
    const char *sdp4 = "v=0\nm=audio 0 RTP/AVP 97\na=rtpmap:97 PCMU/16000\na=control:track2\n"
                       "m=video 0 RTP/AVP 96\na=rtpmap:96 H264/90000\na=control:track1\n"
                       "m=audio 0 RTP/AVP 8\na=control:track3\n";
    assert(rtsp_parse_sdp(sdp4, strlen(sdp4), "rtsp://cam/x/", &s) == 0);
    assert(s.payload_type == 96 && !strcmp(s.control, "rtsp://cam/x/track1"));
    assert(s.a_payload_type == 97 && s.a_codec == RTSP_AUDIO_PCMU && s.a_rate == 16000);
    assert(!strcmp(s.a_control, "rtsp://cam/x/track2"));
    const char *sdp5 = "v=0\nm=video 0 RTP/AVP 96\nm=audio 0 RTP/AVP 98\na=rtpmap:98 MPEG4-GENERIC/16000\n";
    assert(rtsp_parse_sdp(sdp5, strlen(sdp5), "rtsp://cam/", &s) == 0 && s.a_codec == RTSP_AUDIO_NONE);

    const char *sdp2 = "v=0\nm=video 0 RTP/AVP 97\na=rtpmap:97 H265/90000\na=control:rtsp://cam/live/track0\n";
    assert(rtsp_parse_sdp(sdp2, strlen(sdp2), "rtsp://cam/live", &s) == 0);
    assert(s.payload_type == 97 && !s.h264 && !strcmp(s.control, "rtsp://cam/live/track0") && !s.params_len);
    assert(s.a_payload_type == -1 && s.a_codec == RTSP_AUDIO_NONE);
    const char *sdp3 = "v=0\nm=video 0 RTP/AVP 96\na=control:stream=0\n";
    assert(rtsp_parse_sdp(sdp3, strlen(sdp3), "rtsp://cam/live", &s) == 0 && !strcmp(s.control, "rtsp://cam/live/stream=0"));
    assert(rtsp_parse_sdp("v=0\nm=audio 0 RTP/AVP 8\n", 23, "rtsp://cam/", &s) == -1);
}

static void test_interleaved(void)
{
    uint8_t b[128];
    size_t o = 0;
    const uint8_t f1[] = { '$', 0, 0, 3, 'a', 'b', 'c' };
    memcpy(b, f1, sizeof f1);
    o += sizeof f1;
    const char *resp = "RTSP/1.0 200 OK\r\nCSeq: 9\r\nContent-Length: 2\r\n\r\nxy";
    memcpy(b + o, resp, strlen(resp));
    o += strlen(resp);
    const uint8_t f2[] = { '$', 1, 0, 1, 'z' };
    memcpy(b + o, f2, sizeof f2);
    o += sizeof f2;

    int ch;
    size_t off, n;
    assert(rtsp_interleaved_next(b, 3, &ch, &off, &n) == 0);
    assert(rtsp_interleaved_next(b, 6, &ch, &off, &n) == 0);
    int k = rtsp_interleaved_next(b, o, &ch, &off, &n);
    assert(k == 7 && ch == 0 && off == 4 && n == 3 && !memcmp(b + off, "abc", 3));
    assert(rtsp_interleaved_next(b + k, strlen(resp) - 1, &ch, &off, &n) == 0);
    int k2 = rtsp_interleaved_next(b + k, o - (size_t)k, &ch, &off, &n);
    assert(k2 == (int)strlen(resp) && ch == -1);
    int k3 = rtsp_interleaved_next(b + k + k2, o - (size_t)(k + k2), &ch, &off, &n);
    assert(k3 == 5 && ch == 1 && n == 1);
    assert(rtsp_interleaved_next((const uint8_t *)"\x01xyz", 4, &ch, &off, &n) == -1);
}

static size_t rtp(uint8_t *o, uint16_t seq, uint32_t ts, int marker, const uint8_t *pl, size_t n)
{
    o[0] = 0x80;
    o[1] = (uint8_t)((marker ? 0x80 : 0) | 96);
    o[2] = (uint8_t)(seq >> 8);
    o[3] = (uint8_t)seq;
    o[4] = (uint8_t)(ts >> 24); o[5] = (uint8_t)(ts >> 16); o[6] = (uint8_t)(ts >> 8); o[7] = (uint8_t)ts;
    memset(o + 8, 0x11, 4);
    memcpy(o + 12, pl, n);
    return 12 + n;
}

static void test_depay(void)
{
    static uint8_t out[256];
    h264_depay_t d;
    h264_au_t au;
    uint8_t p[300];
    h264_depay_init(&d, out, sizeof out, 96);

    const uint8_t sps[] = { 0x67, 1, 2 }, pps[] = { 0x68, 3 };
    assert(h264_depay_push(&d, p, rtp(p, 10, 1000, 0, sps, 3), &au) == 0);
    assert(h264_depay_push(&d, p, rtp(p, 11, 1000, 0, pps, 2), &au) == 0);
    const uint8_t fu1[] = { 0x7c, 0x85, 'A', 'B' }, fu2[] = { 0x7c, 0x05, 'C' }, fu3[] = { 0x7c, 0x45, 'D' };
    assert(h264_depay_push(&d, p, rtp(p, 12, 1000, 0, fu1, 4), &au) == 0);
    assert(h264_depay_push(&d, p, rtp(p, 13, 1000, 0, fu2, 3), &au) == 0);
    assert(h264_depay_push(&d, p, rtp(p, 14, 1000, 1, fu3, 3), &au) == 1);
    static const uint8_t want[] = { 0, 0, 0, 1, 0x67, 1, 2, 0, 0, 0, 1, 0x68, 3, 0, 0, 0, 1, 0x65, 'A', 'B', 'C', 'D' };
    assert(au.len == sizeof want && !memcmp(out, want, sizeof want) && au.idr && au.sps && au.ts == 1000);

    const uint8_t stap[] = { 0x78, 0, 2, 0x41, 'x', 0, 3, 0x41, 'y', 'z' };
    assert(h264_depay_push(&d, p, rtp(p, 15, 4000, 1, stap, sizeof stap), &au) == 1);
    static const uint8_t want2[] = { 0, 0, 0, 1, 0x41, 'x', 0, 0, 0, 1, 0x41, 'y', 'z' };
    assert(au.len == sizeof want2 && !memcmp(out, want2, sizeof want2) && !au.idr && !au.sps && au.ts == 4000);

    const uint8_t sl[] = { 0x41, 'q' };
    assert(h264_depay_push(&d, p, rtp(p, 16, 7000, 0, fu1, 4), &au) == 0);
    assert(h264_depay_push(&d, p, rtp(p, 18, 7000, 1, fu3, 3), &au) == 0);
    assert(d.dropped == 1);
    assert(h264_depay_push(&d, p, rtp(p, 19, 10000, 1, sl, 2), &au) == 1 && au.len == 6);

    assert(h264_depay_push(&d, p, rtp(p, 20, 13000, 1, fu3, 3), &au) == 0 && d.dropped == 2);

    assert(h264_depay_push(&d, p, rtp(p, 21, 16000, 0, sl, 2), &au) == 0);
    assert(h264_depay_push(&d, p, rtp(p, 22, 19000, 1, sl, 2), &au) == 1 && au.len == 6 && d.dropped == 3);

    uint8_t big[200];
    memset(big, 0x55, sizeof big);
    big[0] = 0x41;
    assert(h264_depay_push(&d, p, rtp(p, 23, 22000, 0, big, sizeof big), &au) == 0);
    assert(h264_depay_push(&d, p, rtp(p, 24, 22000, 1, big, sizeof big), &au) == 0 && d.dropped == 4);

    size_t n = rtp(p, 25, 25000, 1, sl, 2);
    p[1] = 0x80 | 8;
    assert(h264_depay_push(&d, p, n, &au) == -1);
    p[1] = 0x80 | 96;
    p[0] = 0x40;
    assert(h264_depay_push(&d, p, n, &au) == -1);
    assert(h264_depay_push(&d, p, 8, &au) == -1);

    uint8_t q[64] = { 0xB1, 0x80 | 96, 0, 25, 0, 0, 0x75, 0x30, 1, 2, 3, 4,
                      9, 9, 9, 9,
                      0xBE, 0xDE, 0, 1, 7, 7, 7, 7,
                      0x41, 'w', 0, 0, 3 };
    assert(h264_depay_push(&d, q, 29, &au) == 1 && au.len == 6 && out[4] == 0x41 && out[5] == 'w');
}

static void test_lag(void)
{
    rtsp_lag_t l;
    rtsp_lag_init(&l, 1000);
    for (int i = 0; i < 30; i++) assert(rtsp_lag_admit(&l, 1000u + 6000u * (uint32_t)i, i == 0, i * 66667LL));
    assert(l.lag_ms < 10);
    int64_t now = 30 * 66667LL;
    int first_skip = -1;
    for (int i = 30; i < 60; i++, now += 150000) {
        const bool ok = rtsp_lag_admit(&l, 1000u + 6000u * (uint32_t)i, false, now);
        if (!ok && first_skip < 0) first_skip = i;
        if (first_skip >= 0) assert(!ok);
    }
    assert(first_skip > 35 && first_skip < 50 && l.skipped > 0);
    assert(rtsp_lag_admit(&l, 1000u + 6000u * 60, true, now));
    rtsp_lag_init(&l, 1000);
    assert(rtsp_lag_admit(&l, 0xFFFFF000u, true, 0));
    assert(rtsp_lag_admit(&l, 0xFFFFF000u + 6000u, false, 66667) && l.lag_ms < 10);
    assert(rtsp_lag_admit(&l, 0xFFFFF000u + 12000u, false, 70000) && l.lag_ms == 0);
}

static void test_rtp_payload(void)
{
    uint8_t p[40] = { 0x80, 0x08, 0x12, 0x34, 0, 0, 0x01, 0x40 };
    size_t off, n;
    uint16_t seq;
    uint32_t ts;
    assert(rtsp_rtp_payload(p, 20, &off, &n, &seq, &ts) == 8 && off == 12 && n == 8);
    assert(seq == 0x1234 && ts == 0x140);
    uint8_t q[40] = { 0xB1, 0x88 };
    q[16 + 2] = 0; q[16 + 3] = 1;
    q[39] = 3;
    assert(rtsp_rtp_payload(q, 40, &off, &n, NULL, NULL) == 8 && off == 24 && n == 13);
    assert(rtsp_rtp_payload(q, 8, &off, &n, NULL, NULL) == -1);
    q[0] = 0x40;
    assert(rtsp_rtp_payload(q, 40, &off, &n, NULL, NULL) == -1);
}

static void test_g711(void)
{
    assert(rtsp_alaw_to_pcm(0xD5) == 8 && rtsp_alaw_to_pcm(0x55) == -8);
    assert(rtsp_alaw_to_pcm(0xAA) == 32256 && rtsp_alaw_to_pcm(0x2A) == -32256);
    assert(rtsp_ulaw_to_pcm(0xFF) == 0 && rtsp_ulaw_to_pcm(0x7F) == 0);
    assert(rtsp_ulaw_to_pcm(0x80) == 32124 && rtsp_ulaw_to_pcm(0x00) == -32124);
    int prev = -1;
    for (int seg = 0; seg < 8; seg++)
        for (int m = 0; m < 16; m++) {
            const int v = rtsp_alaw_to_pcm((uint8_t)((0x80 | (seg << 4) | m) ^ 0x55));
            assert(v > prev);
            prev = v;
        }
    const uint8_t in[2] = { 0xD5, 0xFF };
    int16_t out[2];
    rtsp_g711_decode(RTSP_AUDIO_PCMA, in, 1, out);
    assert(out[0] == 8);
    rtsp_g711_decode(RTSP_AUDIO_PCMU, in + 1, 1, out);
    assert(out[0] == 0);
}

static void test_pcmring(void)
{
    int16_t buf[10], out[4], in[12];
    for (int i = 0; i < 12; i++) in[i] = (int16_t)(i + 1);
    rtsp_pcmring_t r;
    rtsp_pcmring_init(&r, buf, 10, 6);
    rtsp_pcmring_push(&r, in, 4);
    assert(rtsp_pcmring_pop(&r, out, 4) == 0 && out[0] == 0 && out[3] == 0);
    rtsp_pcmring_push(&r, in + 4, 4);
    assert(rtsp_pcmring_pop(&r, out, 4) == 4 && out[0] == 1 && out[3] == 4);
    assert(rtsp_pcmring_pop(&r, out, 4) == 4 && out[0] == 5 && out[3] == 8);
    assert(rtsp_pcmring_pop(&r, out, 4) == 0 && r.underruns == 1);
    rtsp_pcmring_push(&r, in, 8);
    rtsp_pcmring_push(&r, in + 8, 4);
    assert(r.fill == 10 && r.dropped == 2);
    assert(rtsp_pcmring_pop(&r, out, 4) == 4 && out[0] == 3 && out[3] == 6);
    assert(rtsp_pcmring_pop(&r, out, 4) == 4 && out[0] == 7 && out[3] == 10);
    assert(rtsp_pcmring_pop(&r, out, 4) == 2 && out[0] == 11 && out[1] == 12 && out[2] == 0);
    assert(r.underruns == 2);
    rtsp_pcmring_push(&r, in, 12);
    assert(r.fill == 10 && rtsp_pcmring_pop(&r, out, 1) == 1 && out[0] == 3);
}

static void test_url_list(void)
{
    char u[64];
    assert(rtsp_url_list_count("") == 0 && rtsp_url_list_count(NULL) == 0 && rtsp_url_list_count(" ;, ") == 0);
    const char *l = " rtsp://a/x;rtsp://u:p%3Bw@b:8554/y , rtsp://c/z\nrtsp://d ";
    assert(rtsp_url_list_count(l) == 4);
    assert(rtsp_url_list_get(l, 0, u, sizeof u) == 0 && !strcmp(u, "rtsp://a/x"));
    assert(rtsp_url_list_get(l, 1, u, sizeof u) == 0 && !strcmp(u, "rtsp://u:p%3Bw@b:8554/y"));
    assert(rtsp_url_list_get(l, 2, u, sizeof u) == 0 && !strcmp(u, "rtsp://c/z"));
    assert(rtsp_url_list_get(l, 3, u, sizeof u) == 0 && !strcmp(u, "rtsp://d"));
    assert(rtsp_url_list_get(l, 4, u, sizeof u) == -1 && rtsp_url_list_get(l, -1, u, sizeof u) == -1);
    assert(rtsp_url_list_get(l, 0, u, 10) == -1 && rtsp_url_list_get(l, 0, u, 11) == 0);
    rtsp_url_t r;
    assert(rtsp_url_list_get(l, 1, u, sizeof u) == 0 && rtsp_parse_url(u, &r) == 0 && !strcmp(r.pass, "p;w"));
}

int main(void)
{
    test_url();
    test_url_list();
    test_md5_base64();
    test_response();
    test_auth();
    test_sdp();
    test_interleaved();
    test_depay();
    test_lag();
    test_rtp_payload();
    test_g711();
    test_pcmring();
    puts("test_rtspc OK");
    return 0;
}
