#pragma once
#include <stddef.h>
static inline int sysctlbyname(const char *name, void *old, size_t *oldlen, const void *nw, size_t nwlen)
{
    (void)name; (void)old; (void)oldlen; (void)nw; (void)nwlen;
    return -1;
}
