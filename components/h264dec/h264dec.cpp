#include "h264dec.h"
#include <cstring>
#include <new>
#include "codec_api.h"

struct h264dec {
    ISVCDecoder *dec;
};

extern "C" h264dec_t *h264dec_new(void)
{
    h264dec_t *d = new (std::nothrow) h264dec_t();
    if (!d) return nullptr;
    if (WelsCreateDecoder(&d->dec) != 0 || !d->dec) {
        delete d;
        return nullptr;
    }
    int quiet = WELS_LOG_QUIET;
    d->dec->SetOption(DECODER_OPTION_TRACE_LEVEL, &quiet);
    SDecodingParam p;
    memset(&p, 0, sizeof p);
    p.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
    p.eEcActiveIdc = ERROR_CON_SLICE_COPY;
    if (d->dec->Initialize(&p) != 0) {
        WelsDestroyDecoder(d->dec);
        delete d;
        return nullptr;
    }
    return d;
}

extern "C" int h264dec_decode(h264dec_t *d, const uint8_t *au, size_t len, h264dec_pic_t *pic)
{
    unsigned char *yuv[3] = { nullptr, nullptr, nullptr };
    SBufferInfo bi;
    memset(&bi, 0, sizeof bi);
    const DECODING_STATE st = d->dec->DecodeFrameNoDelay(au, (int)len, yuv, &bi);
    if (bi.iBufferStatus == 1 && yuv[0]) {
        pic->y = yuv[0];
        pic->u = yuv[1];
        pic->v = yuv[2];
        pic->w = bi.UsrData.sSystemBuffer.iWidth;
        pic->h = bi.UsrData.sSystemBuffer.iHeight;
        pic->y_stride = bi.UsrData.sSystemBuffer.iStride[0];
        pic->c_stride = bi.UsrData.sSystemBuffer.iStride[1];
        return 1;
    }
    return st == dsErrorFree ? 0 : -1;
}

extern "C" void h264dec_free(h264dec_t *d)
{
    if (!d) return;
    d->dec->Uninitialize();
    WelsDestroyDecoder(d->dec);
    delete d;
}
