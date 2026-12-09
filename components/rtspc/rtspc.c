#include "rtspc.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy(char *dst, size_t cap, const char *src, size_t n)
{
    if (!cap) return;
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool prefix_ci(const char *s, size_t len, const char *p)
{
    const size_t n = strlen(p);
    if (len < n) return false;
    for (size_t i = 0; i < n; i++)
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)p[i])) return false;
    return true;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static void unescape(char *dst, size_t cap, const char *src, size_t n)
{
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < cap; i++) {
        if (src[i] == '%' && i + 2 < n && hexval(src[i + 1]) >= 0 && hexval(src[i + 2]) >= 0) {
            dst[o++] = (char)(hexval(src[i + 1]) * 16 + hexval(src[i + 2]));
            i += 2;
        } else {
            dst[o++] = src[i];
        }
    }
    if (cap) dst[o] = '\0';
}

static bool is_list_sep(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';';
}

static const char *list_item(const char *list, int idx, size_t *len)
{
    for (const char *p = list ? list : ""; *p;) {
        while (*p && is_list_sep(*p)) p++;
        if (!*p) break;
        const char *start = p;
        while (*p && !is_list_sep(*p)) p++;
        if (idx-- == 0) {
            *len = (size_t)(p - start);
            return start;
        }
    }
    return NULL;
}

int rtsp_url_list_count(const char *list)
{
    int n = 0;
    size_t len;
    while (list_item(list, n, &len)) n++;
    return n;
}

int rtsp_url_list_get(const char *list, int idx, char *out, size_t cap)
{
    size_t len;
    const char *item = idx >= 0 ? list_item(list, idx, &len) : NULL;
    if (!item || len >= cap) return -1;
    memcpy(out, item, len);
    out[len] = '\0';
    return 0;
}

int rtsp_parse_url(const char *in, rtsp_url_t *u)
{
    memset(u, 0, sizeof *u);
    if (!in || !prefix_ci(in, strlen(in), "rtsp://")) return -1;
    const char *a = in + 7;
    const char *slash = strchr(a, '/');
    const char *end = slash ? slash : a + strlen(a);
    const char *at = NULL;
    for (const char *p = a; p < end; p++)
        if (*p == '@') at = p;
    const char *h = a;
    if (at) {
        const char *colon = memchr(a, ':', (size_t)(at - a));
        if (colon) {
            unescape(u->user, sizeof u->user, a, (size_t)(colon - a));
            unescape(u->pass, sizeof u->pass, colon + 1, (size_t)(at - colon - 1));
        } else {
            unescape(u->user, sizeof u->user, a, (size_t)(at - a));
        }
        h = at + 1;
    }
    const char *colon = memchr(h, ':', (size_t)(end - h));
    const char *hend = colon ? colon : end;
    if (hend == h || (size_t)(hend - h) >= sizeof u->host) return -1;
    copy(u->host, sizeof u->host, h, (size_t)(hend - h));
    u->port = 554;
    if (colon) {
        char *e;
        const long port = strtol(colon + 1, &e, 10);
        if (e != end || port <= 0 || port > 65535) return -1;
        u->port = (int)port;
    }
    const int n = snprintf(u->url, sizeof u->url, "rtsp://%.*s%s", (int)(end - h), h, slash ? slash : "/");
    return n > 0 && (size_t)n < sizeof u->url ? 0 : -1;
}

static const char *find_blank_line(const char *buf, size_t len)
{
    for (size_t i = 0; i + 3 < len; i++)
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') return buf + i + 4;
    return NULL;
}

static void auth_param(const char *s, size_t n, const char *name, char *dst, size_t cap)
{
    const size_t k = strlen(name);
    for (size_t i = 0; i + k < n; i++) {
        if ((i == 0 || s[i - 1] == ' ' || s[i - 1] == ',') && prefix_ci(s + i, n - i, name) && s[i + k] == '=') {
            const char *v = s + i + k + 1, *e;
            const char *lim = s + n;
            if (v < lim && *v == '"') {
                v++;
                e = memchr(v, '"', (size_t)(lim - v));
                if (!e) e = lim;
            } else {
                e = v;
                while (e < lim && *e != ',' && *e != ' ') e++;
            }
            copy(dst, cap, v, (size_t)(e - v));
            return;
        }
    }
}

int rtsp_parse_response(const char *buf, size_t len, rtsp_resp_t *r)
{
    memset(r, 0, sizeof *r);
    r->timeout_s = 60;
    if (len < 9) {
        for (size_t i = 0; i < len; i++)
            if (toupper((unsigned char)buf[i]) != "RTSP/1.0 "[i]) return -1;
        return 0;
    }
    if (!prefix_ci(buf, len, "RTSP/1.")) return -1;
    const char *body = find_blank_line(buf, len);
    if (!body) return 0;
    r->header_len = (size_t)(body - buf);
    const char *sp = memchr(buf, ' ', r->header_len);
    if (!sp) return -1;
    r->status = atoi(sp + 1);
    const char *line = memchr(buf, '\n', r->header_len);
    while (line && line + 1 < body) {
        line++;
        const char *eol = memchr(line, '\n', (size_t)(body - line));
        if (!eol) break;
        size_t n = (size_t)(eol - line);
        if (n && line[n - 1] == '\r') n--;
        const char *colon = memchr(line, ':', n);
        if (colon) {
            const char *v = colon + 1;
            while (v < line + n && *v == ' ') v++;
            const size_t vn = (size_t)(line + n - v);
            const size_t kn = (size_t)(colon - line);
            if (kn == 4 && prefix_ci(line, kn, "CSeq")) {
                r->cseq = atoi(v);
            } else if (kn == 14 && prefix_ci(line, kn, "Content-Length")) {
                r->content_len = (size_t)strtoul(v, NULL, 10);
            } else if (kn == 12 && prefix_ci(line, kn, "Content-Base")) {
                copy(r->content_base, sizeof r->content_base, v, vn);
            } else if (kn == 7 && prefix_ci(line, kn, "Session")) {
                const char *semi = memchr(v, ';', vn);
                copy(r->session, sizeof r->session, v, semi ? (size_t)(semi - v) : vn);
                if (semi) {
                    char t[16] = "";
                    auth_param(semi + 1, (size_t)(line + n - semi - 1), "timeout", t, sizeof t);
                    if (atoi(t) > 0) r->timeout_s = atoi(t);
                }
            } else if (kn == 16 && prefix_ci(line, kn, "WWW-Authenticate")) {
                if (prefix_ci(v, vn, "Digest ")) {
                    r->auth_digest = true;
                    auth_param(v + 7, vn - 7, "realm", r->realm, sizeof r->realm);
                    auth_param(v + 7, vn - 7, "nonce", r->nonce, sizeof r->nonce);
                } else if (prefix_ci(v, vn, "Basic")) {
                    r->auth_basic = true;
                    if (!r->auth_digest) auth_param(v + 5, vn - 5, "realm", r->realm, sizeof r->realm);
                }
            }
        }
        line = eol;
    }
    const size_t total = r->header_len + r->content_len;
    return total <= len ? (int)total : 0;
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int rtsp_base64_decode(const char *in, size_t n, uint8_t *out, size_t cap)
{
    uint32_t acc = 0;
    int bits = 0;
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        const char c = in[i];
        if (c == '=') break;
        const char *p = c ? strchr(B64, c) : NULL;
        if (!p) return -1;
        acc = (acc << 6) | (uint32_t)(p - B64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= cap) return -1;
            out[o++] = (uint8_t)(acc >> bits);
        }
    }
    return (int)o;
}

int rtsp_base64_encode(const uint8_t *in, size_t n, char *out, size_t cap)
{
    const size_t need = (n + 2) / 3 * 4;
    if (need + 1 > cap) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = B64[v >> 18 & 63];
        out[o++] = B64[v >> 12 & 63];
        out[o++] = i + 1 < n ? B64[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? B64[v & 63] : '=';
    }
    out[o] = '\0';
    return (int)o;
}

typedef struct {
    uint32_t h[4];
    uint64_t n;
    uint8_t blk[64];
} md5_t;

static uint32_t rol(uint32_t x, int c) { return x << c | x >> (32 - c); }

static void md5_block(md5_t *m, const uint8_t *p)
{
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
    };
    static const int R[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 };
    uint32_t w[16];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[i * 4] | (uint32_t)p[i * 4 + 1] << 8 | (uint32_t)p[i * 4 + 2] << 16 | (uint32_t)p[i * 4 + 3] << 24;
    uint32_t a = m->h[0], b = m->h[1], c = m->h[2], d = m->h[3];
    for (int i = 0; i < 64; i++) {
        uint32_t f;
        int g;
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
        else { f = c ^ (b | ~d); g = (7 * i) & 15; }
        const uint32_t t = d;
        d = c;
        c = b;
        b = b + rol(a + f + K[i] + w[g], R[(i >> 4) * 4 + (i & 3)]);
        a = t;
    }
    m->h[0] += a; m->h[1] += b; m->h[2] += c; m->h[3] += d;
}

static void md5_update(md5_t *m, const uint8_t *p, size_t n)
{
    while (n--) {
        m->blk[m->n++ & 63] = *p++;
        if ((m->n & 63) == 0) md5_block(m, m->blk);
    }
}

void rtsp_md5_hex(const void *data, size_t len, char out[33])
{
    md5_t m = { { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 }, 0, { 0 } };
    md5_update(&m, data, len);
    const uint64_t bits = m.n * 8;
    const uint8_t pad = 0x80, zero = 0;
    md5_update(&m, &pad, 1);
    while ((m.n & 63) != 56) md5_update(&m, &zero, 1);
    for (int i = 0; i < 8; i++) {
        const uint8_t b = (uint8_t)(bits >> (8 * i));
        md5_update(&m, &b, 1);
    }
    for (int i = 0; i < 16; i++) sprintf(out + 2 * i, "%02x", (unsigned)(m.h[i / 4] >> (8 * (i % 4))) & 0xff);
}

int rtsp_auth_header(char *dst, size_t cap, const rtsp_url_t *u, const rtsp_resp_t *ch, const char *method,
                     const char *uri)
{
    if (!cap) return -1;
    dst[0] = '\0';
    if (!ch || !u->user[0] || (!ch->auth_digest && !ch->auth_basic)) return 0;
    char tmp[256];
    if (ch->auth_digest) {
        char ha1[33], ha2[33], resp[33];
        int n = snprintf(tmp, sizeof tmp, "%s:%s:%s", u->user, ch->realm, u->pass);
        rtsp_md5_hex(tmp, (size_t)n, ha1);
        n = snprintf(tmp, sizeof tmp, "%s:%s", method, uri);
        rtsp_md5_hex(tmp, (size_t)n, ha2);
        n = snprintf(tmp, sizeof tmp, "%s:%s:%s", ha1, ch->nonce, ha2);
        rtsp_md5_hex(tmp, (size_t)n, resp);
        n = snprintf(dst, cap,
                     "Authorization: Digest username=\"%s\", realm=\"%s\", nonce=\"%s\", uri=\"%s\", response=\"%s\"\r\n",
                     u->user, ch->realm, ch->nonce, uri, resp);
        return n > 0 && (size_t)n < cap ? 0 : -1;
    }
    const int n = snprintf(tmp, sizeof tmp, "%s:%s", u->user, u->pass);
    char b64[360];
    if (rtsp_base64_encode((const uint8_t *)tmp, (size_t)n, b64, sizeof b64) < 0) return -1;
    const int m = snprintf(dst, cap, "Authorization: Basic %s\r\n", b64);
    return m > 0 && (size_t)m < cap ? 0 : -1;
}

static void resolve_control(char *dst, size_t cap, const char *base, const char *ctl, size_t n)
{
    if (prefix_ci(ctl, n, "rtsp://")) {
        copy(dst, cap, ctl, n);
    } else if (n == 1 && ctl[0] == '*') {
        copy(dst, cap, base, strlen(base));
    } else {
        const size_t bl = strlen(base);
        snprintf(dst, cap, "%s%s%.*s", base, bl && base[bl - 1] == '/' ? "" : "/", (int)n, ctl);
    }
}

static void add_param_set(rtsp_sdp_t *s, const char *b64, size_t n)
{
    uint8_t tmp[256];
    const int k = rtsp_base64_decode(b64, n, tmp, sizeof tmp);
    if (k <= 0 || s->params_len + 4 + (size_t)k > sizeof s->params) return;
    static const uint8_t sc[4] = { 0, 0, 0, 1 };
    memcpy(s->params + s->params_len, sc, 4);
    memcpy(s->params + s->params_len + 4, tmp, (size_t)k);
    s->params_len += 4 + (size_t)k;
}

int rtsp_parse_sdp(const char *sdp, size_t len, const char *base, rtsp_sdp_t *s)
{
    memset(s, 0, sizeof *s);
    s->payload_type = -1;
    s->a_payload_type = -1;
    bool in_video = false, found = false, in_audio = false, found_audio = false;
    const char *p = sdp, *end = sdp + len;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (!eol) eol = end;
        size_t n = (size_t)(eol - p);
        if (n && p[n - 1] == '\r') n--;
        if (prefix_ci(p, n, "m=")) {
            in_video = !found && prefix_ci(p, n, "m=video ");
            in_audio = !found_audio && prefix_ci(p, n, "m=audio ");
            if (in_audio) {
                found_audio = true;
                const char *q = p + 8;
                int spaces = 0;
                while (q < p + n && spaces < 2) if (*q++ == ' ') spaces++;
                s->a_payload_type = atoi(q);
                if (s->a_payload_type == 8) s->a_codec = RTSP_AUDIO_PCMA;
                if (s->a_payload_type == 0) s->a_codec = RTSP_AUDIO_PCMU;
                s->a_rate = 8000;
                copy(s->a_control, sizeof s->a_control, base, strlen(base));
            }
            if (in_video) {
                found = true;
                const char *q = p + 8;
                int spaces = 0;
                while (q < p + n && spaces < 2) if (*q++ == ' ') spaces++;
                s->payload_type = atoi(q);
                copy(s->control, sizeof s->control, base, strlen(base));
            }
        } else if (in_audio && prefix_ci(p, n, "a=control:")) {
            resolve_control(s->a_control, sizeof s->a_control, base, p + 10, n - 10);
        } else if (in_audio && prefix_ci(p, n, "a=rtpmap:")) {
            const char *q = memchr(p, ' ', n);
            if (atoi(p + 9) == s->a_payload_type && q) {
                const size_t rest = (size_t)(p + n - q - 1);
                s->a_codec = prefix_ci(q + 1, rest, "PCMA/") ? RTSP_AUDIO_PCMA
                           : prefix_ci(q + 1, rest, "PCMU/") ? RTSP_AUDIO_PCMU : RTSP_AUDIO_NONE;
                const char *sl = memchr(q, '/', (size_t)(p + n - q));
                if (sl) s->a_rate = atoi(sl + 1);
            }
        } else if (in_video && prefix_ci(p, n, "a=control:")) {
            resolve_control(s->control, sizeof s->control, base, p + 10, n - 10);
        } else if (in_video && prefix_ci(p, n, "a=rtpmap:")) {
            const char *q = memchr(p, ' ', n);
            if (atoi(p + 9) == s->payload_type && q) s->h264 = prefix_ci(q + 1, (size_t)(p + n - q - 1), "H264/");
        } else if (in_video && prefix_ci(p, n, "a=fmtp:")) {
            for (size_t i = 0; i + 21 <= n; i++) {
                if (prefix_ci(p + i, n - i, "sprop-parameter-sets=")) {
                    const char *v = p + i + 21, *lim = p + n;
                    while (v < lim && *v != ';' && *v != ' ') {
                        const char *e = v;
                        while (e < lim && *e != ',' && *e != ';' && *e != ' ') e++;
                        add_param_set(s, v, (size_t)(e - v));
                        v = (e < lim && *e == ',') ? e + 1 : e;
                    }
                    break;
                }
            }
        }
        p = eol + 1;
    }
    return found ? 0 : -1;
}

int rtsp_interleaved_next(const uint8_t *buf, size_t len, int *channel, size_t *off, size_t *plen)
{
    if (!len) return 0;
    if (buf[0] == '$') {
        if (len < 4) return 0;
        const size_t n = (size_t)buf[2] << 8 | buf[3];
        if (len < 4 + n) return 0;
        *channel = buf[1];
        *off = 4;
        *plen = n;
        return (int)(4 + n);
    }
    if (!isupper(buf[0])) return -1;
    const char *body = find_blank_line((const char *)buf, len);
    if (!body) return len > 4096 ? -1 : 0;
    rtsp_resp_t r;
    size_t total = (size_t)((const uint8_t *)body - buf);
    const int k = rtsp_parse_response((const char *)buf, len, &r);
    if (k == 0) return 0;
    if (k > 0) total = (size_t)k;
    if (len < total) return 0;
    *channel = -1;
    *off = 0;
    *plen = total;
    return (int)total;
}

void h264_depay_init(h264_depay_t *d, uint8_t *buf, size_t cap, int payload_type)
{
    memset(d, 0, sizeof *d);
    d->buf = buf;
    d->cap = cap;
    d->payload_type = payload_type;
}

static void put(h264_depay_t *d, const uint8_t *p, size_t n)
{
    if (d->broken) return;
    if (d->len + n > d->cap) {
        d->broken = true;
        return;
    }
    memcpy(d->buf + d->len, p, n);
    d->len += n;
}

static void put_nal_start(h264_depay_t *d, uint8_t hdr)
{
    static const uint8_t sc[4] = { 0, 0, 0, 1 };
    put(d, sc, 4);
    put(d, &hdr, 1);
    const int t = hdr & 0x1f;
    if (t == 5) d->idr = true;
    if (t == 7) d->sps = true;
}

int h264_depay_push(h264_depay_t *d, const uint8_t *pkt, size_t len, h264_au_t *au)
{
    if (len < 12 || (pkt[0] >> 6) != 2) return -1;
    const bool marker = pkt[1] & 0x80;
    const int pt = pkt[1] & 0x7f;
    if (d->payload_type >= 0 && pt != d->payload_type) return -1;
    const uint16_t seq = (uint16_t)(pkt[2] << 8 | pkt[3]);
    const uint32_t ts = (uint32_t)pkt[4] << 24 | (uint32_t)pkt[5] << 16 | (uint32_t)pkt[6] << 8 | pkt[7];
    size_t hdr = 12 + 4u * (pkt[0] & 0x0f);
    if (pkt[0] & 0x10) {
        if (len < hdr + 4) return -1;
        hdr += 4 + 4u * (size_t)(pkt[hdr + 2] << 8 | pkt[hdr + 3]);
    }
    size_t end = len;
    if (pkt[0] & 0x20) {
        if (pkt[len - 1] > len) return -1;
        end -= pkt[len - 1];
    }
    if (end <= hdr) return -1;
    const uint8_t *p = pkt + hdr;
    const size_t n = end - hdr;

    const bool gap = d->have_seq && seq != (uint16_t)(d->seq + 1);
    d->seq = seq;
    d->have_seq = true;
    if (d->len && ts != d->ts) {
        d->dropped++;
        d->len = 0;
    }
    if (!d->len && !d->in_fu) {
        d->broken = false;
        d->idr = d->sps = false;
    }
    if (d->len == 0) d->ts = ts;
    if (gap) d->broken = true;

    const int type = p[0] & 0x1f;
    if (type >= 1 && type <= 23) {
        put_nal_start(d, p[0]);
        put(d, p + 1, n - 1);
        d->in_fu = false;
    } else if (type == 24) {
        size_t o = 1;
        while (o + 2 <= n) {
            const size_t sz = (size_t)p[o] << 8 | p[o + 1];
            o += 2;
            if (!sz || o + sz > n) {
                d->broken = true;
                break;
            }
            put_nal_start(d, p[o]);
            put(d, p + o + 1, sz - 1);
            o += sz;
        }
    } else if (type == 28) {
        if (n < 2) return -1;
        const bool start = p[1] & 0x80, stop = p[1] & 0x40;
        if (start) {
            put_nal_start(d, (uint8_t)((p[0] & 0xe0) | (p[1] & 0x1f)));
            d->in_fu = true;
        } else if (!d->in_fu) {
            d->broken = true;
        }
        put(d, p + 2, n - 2);
        if (stop) d->in_fu = false;
    } else {
        d->broken = true;
    }

    if (!marker) return 0;
    d->in_fu = false;
    if (d->broken || !d->len) {
        d->dropped++;
        d->len = 0;
        d->broken = false;
        return 0;
    }
    au->len = d->len;
    au->idr = d->idr;
    au->sps = d->sps;
    au->ts = d->ts;
    d->len = 0;
    return 1;
}

void rtsp_lag_init(rtsp_lag_t *l, int max_lag_ms)
{
    memset(l, 0, sizeof *l);
    l->max_lag_ms = max_lag_ms;
}

bool rtsp_lag_admit(rtsp_lag_t *l, uint32_t ts, bool idr, int64_t now_us)
{
    if (!l->synced) {
        l->synced = true;
        l->ts0 = ts;
        l->t0_us = now_us;
    }
    const int64_t media_ms = (int64_t)(int32_t)(ts - l->ts0) / 90;
    l->lag_ms = (int)((now_us - l->t0_us) / 1000 - media_ms);
    if (l->lag_ms < 0) {
        l->ts0 = ts;
        l->t0_us = now_us;
        l->lag_ms = 0;
    }
    if (l->skipping && idr) l->skipping = false;
    else if (!l->skipping && !idr && l->lag_ms > l->max_lag_ms) l->skipping = true;
    if (l->skipping) l->skipped++;
    return !l->skipping;
}

int rtsp_rtp_payload(const uint8_t *pkt, size_t len, size_t *off, size_t *plen, uint16_t *seq, uint32_t *ts)
{
    if (len < 12 || (pkt[0] >> 6) != 2) return -1;
    size_t o = 12 + 4u * (pkt[0] & 0x0F);
    if (pkt[0] & 0x10) {
        if (len < o + 4) return -1;
        o += 4 + 4u * (((size_t)pkt[o + 2] << 8) | pkt[o + 3]);
    }
    size_t end = len;
    if (pkt[0] & 0x20) {
        const size_t pad = pkt[len - 1];
        if (pad > len) return -1;
        end = len - pad;
    }
    if (o > end) return -1;
    *off = o;
    *plen = end - o;
    if (seq) *seq = (uint16_t)((pkt[2] << 8) | pkt[3]);
    if (ts) *ts = ((uint32_t)pkt[4] << 24) | ((uint32_t)pkt[5] << 16) | ((uint32_t)pkt[6] << 8) | pkt[7];
    return pkt[1] & 0x7F;
}

int16_t rtsp_alaw_to_pcm(uint8_t a)
{
    a ^= 0x55;
    int t = (a & 0x0F) << 4;
    const int seg = (a & 0x70) >> 4;
    if (seg == 0) t += 8;
    else if (seg == 1) t += 0x108;
    else t = (t + 0x108) << (seg - 1);
    return (int16_t)((a & 0x80) ? t : -t);
}

int16_t rtsp_ulaw_to_pcm(uint8_t u)
{
    u = (uint8_t)~u;
    int t = ((u & 0x0F) << 3) + 0x84;
    t <<= (u & 0x70) >> 4;
    return (int16_t)((u & 0x80) ? (0x84 - t) : (t - 0x84));
}

void rtsp_g711_decode(int codec, const uint8_t *in, size_t n, int16_t *out)
{
    for (size_t i = 0; i < n; i++)
        out[i] = codec == RTSP_AUDIO_PCMU ? rtsp_ulaw_to_pcm(in[i]) : rtsp_alaw_to_pcm(in[i]);
}

void rtsp_pcmring_init(rtsp_pcmring_t *r, int16_t *buf, size_t cap, size_t prebuf)
{
    memset(r, 0, sizeof *r);
    r->buf = buf;
    r->cap = cap;
    r->prebuf = prebuf < cap ? prebuf : cap;
}

void rtsp_pcmring_push(rtsp_pcmring_t *r, const int16_t *pcm, size_t n)
{
    if (n > r->cap) {
        r->dropped += (uint32_t)(n - r->cap);
        pcm += n - r->cap;
        n = r->cap;
    }
    if (r->fill + n > r->cap) {
        const size_t drop = r->fill + n - r->cap;
        r->rd = (r->rd + drop) % r->cap;
        r->fill -= drop;
        r->dropped += (uint32_t)drop;
    }
    size_t wr = (r->rd + r->fill) % r->cap;
    for (size_t i = 0; i < n; i++) {
        r->buf[wr] = pcm[i];
        if (++wr == r->cap) wr = 0;
    }
    r->fill += n;
}

size_t rtsp_pcmring_pop(rtsp_pcmring_t *r, int16_t *out, size_t n)
{
    if (!r->primed && r->fill >= r->prebuf && r->fill) r->primed = true;
    size_t got = 0;
    if (r->primed) {
        got = r->fill < n ? r->fill : n;
        for (size_t i = 0; i < got; i++) {
            out[i] = r->buf[r->rd];
            if (++r->rd == r->cap) r->rd = 0;
        }
        r->fill -= got;
        if (got < n) {
            r->primed = false;
            r->underruns++;
        }
    }
    memset(out + got, 0, (n - got) * sizeof *out);
    return got;
}
