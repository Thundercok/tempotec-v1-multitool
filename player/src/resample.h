/* Sample rate conversion for outputs that run at one fixed rate (Bluetooth).
 * Polyphase windowed sinc: flat to 20 kHz, images and aliases 75 dB down or
 * more. ALSA's own converter only draws straight lines between samples. */
#ifndef PLAYER_RESAMPLE_H
#define PLAYER_RESAMPLE_H

#include <stdint.h>

#define RS_BLOCK 512               /* frames taken in at a time */
#define RS_TAPS_MAX 256

typedef struct {
    unsigned in, out;              /* Hz; 0: not set up */
    unsigned L, M;                 /* out/in, lowest terms */
    unsigned taps;                 /* per phase */
    unsigned phase;                /* 0..L-1 */
    unsigned skip;                 /* input frames to take before the next output */
    float *tab;                    /* L * taps */
    float hist[(RS_TAPS_MAX + RS_BLOCK) * 2];
} rs_t;

/* 0 on success; -1 for a pair of rates it cannot do (the state is then
 * unusable). The same rates again: keeps the state. */
int rs_setup(rs_t *r, unsigned in, unsigned out);
/* Forgets the past samples (after a seek or a break). */
void rs_reset(rs_t *r);
/* The most frames rs_process can give for n. */
unsigned rs_max_out(const rs_t *r, unsigned n);
/* Takes all n stereo frames, returns the frames written to `out`. */
unsigned rs_process(rs_t *r, const int32_t *in, unsigned n, int32_t *out);
void rs_free(rs_t *r);

#endif
