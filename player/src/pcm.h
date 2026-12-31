/* Sample format helpers. Inside the player a sample is a signed 32-bit value
 * at full scale (a 16-bit sample << 16, a 24-bit one << 8). */
#ifndef PLAYER_PCM_H
#define PLAYER_PCM_H

#include <stdint.h>

static inline int32_t pcm_clip32(int64_t v)
{
    return (int32_t)(v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : v);
}

/* Nearest 16-bit value, no dither (meters, casting, time-stretch input). */
static inline int16_t pcm_s16(int32_t v)
{
    /* Round using the discarded bits. Avoid a 64-bit add/shift per sample
     * on the V1's 32-bit CPU, including at INT32_MAX. */
    int32_t r = (v >> 16) + (((uint32_t)v & 0xffffu) >= 0x8000u);
    return (int16_t)(r > 32767 ? 32767 : r);
}

/* Nearest 24-bit value, sign-extended (ALSA S24_LE). */
static inline int32_t pcm_s24(int32_t v)
{
    int32_t r = (v >> 8) + (((uint32_t)v & 0xffu) >= 0x80u);
    return (int32_t)(r > 8388607 ? 8388607 : r);
}

/* n samples to 16-bit for the DAC. A block that already is 16-bit goes out
 * unchanged; anything finer gets triangular dither, so quiet detail turns
 * into faint hiss and not distortion. *seed is the noise state. */
void pcm_to_s16(int16_t *dst, const int32_t *src, unsigned n, uint32_t *seed);

#endif
