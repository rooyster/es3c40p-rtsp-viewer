#include "decoder_core.h"

namespace WelsDec {
int32_t ExpandBsBuffer(PWelsDecoderContext pCtx, const int kiSrcLen);
int32_t ExpandBsLenBuffer(PWelsDecoderContext pCtx, const int kiCurrLen);

int32_t ExpandBsBuffer(PWelsDecoderContext pCtx, const int32_t kiSrcLen)
{
    return ExpandBsBuffer(pCtx, (int)kiSrcLen);
}

int32_t ExpandBsLenBuffer(PWelsDecoderContext pCtx, const int32_t kiCurrLen)
{
    return ExpandBsLenBuffer(pCtx, (int)kiCurrLen);
}
}
