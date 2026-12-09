#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct h264dec h264dec_t;

typedef struct {
    const uint8_t *y, *u, *v;
    int w, h;
    int y_stride, c_stride;
} h264dec_pic_t;

h264dec_t *h264dec_new(void);
int h264dec_decode(h264dec_t *d, const uint8_t *au, size_t len, h264dec_pic_t *pic);
void h264dec_free(h264dec_t *d);

#ifdef __cplusplus
}
#endif
