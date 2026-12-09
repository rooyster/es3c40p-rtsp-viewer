#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char host[64];
    int port;
    char user[64];
    char pass[64];
    char url[256];
} rtsp_url_t;

int rtsp_parse_url(const char *in, rtsp_url_t *out);

int rtsp_url_list_count(const char *list);
int rtsp_url_list_get(const char *list, int idx, char *out, size_t cap);

typedef struct {
    int status;
    int cseq;
    size_t header_len;
    size_t content_len;
    char session[64];
    int timeout_s;
    char content_base[256];
    bool auth_digest;
    bool auth_basic;
    char realm[128];
    char nonce[128];
} rtsp_resp_t;

int rtsp_parse_response(const char *buf, size_t len, rtsp_resp_t *r);

typedef struct {
    int payload_type;
    bool h264;
    char control[256];
    uint8_t params[256];
    size_t params_len;
    int a_payload_type;
    int a_codec;
    int a_rate;
    char a_control[256];
} rtsp_sdp_t;

enum { RTSP_AUDIO_NONE, RTSP_AUDIO_PCMA, RTSP_AUDIO_PCMU };

int rtsp_parse_sdp(const char *sdp, size_t len, const char *base, rtsp_sdp_t *out);

int rtsp_auth_header(char *dst, size_t cap, const rtsp_url_t *u, const rtsp_resp_t *challenge,
                     const char *method, const char *uri);

int rtsp_base64_decode(const char *in, size_t in_len, uint8_t *out, size_t cap);
int rtsp_base64_encode(const uint8_t *in, size_t len, char *out, size_t cap);
void rtsp_md5_hex(const void *data, size_t len, char out[33]);

int rtsp_interleaved_next(const uint8_t *buf, size_t len, int *channel, size_t *off, size_t *plen);

int rtsp_rtp_payload(const uint8_t *pkt, size_t len, size_t *off, size_t *plen, uint16_t *seq, uint32_t *ts);

int16_t rtsp_alaw_to_pcm(uint8_t a);
int16_t rtsp_ulaw_to_pcm(uint8_t u);
void rtsp_g711_decode(int codec, const uint8_t *in, size_t n, int16_t *out);

typedef struct {
    int16_t *buf;
    size_t cap, rd, fill, prebuf;
    bool primed;
    uint32_t dropped, underruns;
} rtsp_pcmring_t;

void rtsp_pcmring_init(rtsp_pcmring_t *r, int16_t *buf, size_t cap, size_t prebuf);
void rtsp_pcmring_push(rtsp_pcmring_t *r, const int16_t *pcm, size_t n);
size_t rtsp_pcmring_pop(rtsp_pcmring_t *r, int16_t *out, size_t n);

typedef struct {
    uint8_t *buf;
    size_t cap, len;
    uint32_t ts;
    uint16_t seq;
    bool have_seq;
    bool broken;
    bool in_fu;
    bool idr, sps;
    int payload_type;
    uint32_t dropped;
} h264_depay_t;

typedef struct {
    size_t len;
    bool idr, sps;
    uint32_t ts;
} h264_au_t;

void h264_depay_init(h264_depay_t *d, uint8_t *buf, size_t cap, int payload_type);
int h264_depay_push(h264_depay_t *d, const uint8_t *pkt, size_t len, h264_au_t *au);

typedef struct {
    bool synced, skipping;
    uint32_t ts0;
    int64_t t0_us;
    int max_lag_ms;
    int lag_ms;
    uint32_t skipped;
} rtsp_lag_t;

void rtsp_lag_init(rtsp_lag_t *l, int max_lag_ms);
bool rtsp_lag_admit(rtsp_lag_t *l, uint32_t ts, bool idr, int64_t now_us);
