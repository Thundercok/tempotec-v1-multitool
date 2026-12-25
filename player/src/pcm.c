#include "pcm.h"

void pcm_to_s16(int16_t *dst, const int32_t *src, unsigned n, uint32_t *seed)
{
    uint32_t low = 0;
    for (unsigned i = 0; i < n; i++)
        low |= (uint32_t)src[i];
    if (!(low & 0xffff)) {
        for (unsigned i = 0; i < n; i++)
            dst[i] = (int16_t)(src[i] >> 16);
        return;
    }
    uint32_t s = *seed;
    for (unsigned i = 0; i < n; i++) {
        s = s * 1664525u + 1013904223u;
        int32_t a = (int32_t)(s >> 16);
        s = s * 1664525u + 1013904223u;
        int32_t b = (int32_t)(s >> 16);
        int64_t v = ((int64_t)src[i] + a - b + 32768) >> 16;
        dst[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    *seed = s;
}
