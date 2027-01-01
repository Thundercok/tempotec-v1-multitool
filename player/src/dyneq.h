/* Stereo linked, cut-only dynamic equalizer. Processing uses floating point
 * headroom; settings and rate changes are applied by the playback thread. */
#ifndef PLAYER_DYNEQ_H
#define PLAYER_DYNEQ_H

#define DYNEQ_MODES 3       /* Off, Gentle, Medium */
#define DYNEQ_BANDS 3

typedef struct {
    float a1, a2, a3, k;           /* topology preserving state variable filter */
    float z1[2], z2[2];
    float power, gain;             /* linked detector and gain */
    float env_up, env_down, gain_up, gain_down, threshold;
} dyneq_band_t;

typedef struct {
    dyneq_band_t band[DYNEQ_BANDS];
    unsigned rate;
    int mode;
    float mix, target, step;
} dyneq_t;

void dyneq_init(dyneq_t *d);
/* Clear history on a seek or a discontinuity; retain the requested mode. */
void dyneq_reset(dyneq_t *d);
void dyneq_set(dyneq_t *d, int mode, unsigned rate);
/* True during the fade as well as while the effect is on. */
int dyneq_active(const dyneq_t *d);
/* Interleaved stereo, normalized to 1.0 full scale, with headroom. */
void dyneq_process(dyneq_t *d, float *buf, unsigned frames);

#endif
