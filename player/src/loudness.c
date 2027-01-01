#include "loudness.h"

#include <string.h>

#include "eq.h"

#define PI 3.14159265358979323846
#define LN10 2.30258509299404568402

void loudness_init(loudness_t *l)
{
    memset(l, 0, sizeof *l);
    l->dry = l->want_dry = 1;
}

void loudness_reset(loudness_t *l)
{
    memset(l->lp, 0, sizeof l->lp);
    memset(l->hp_lp, 0, sizeof l->hp_lp);
}

static float pole(double hz, unsigned rate)
{
    return (float)(1 - eq_exp(-2 * PI * hz / rate));
}

void loudness_set(loudness_t *l, int mode, unsigned rate, int volume,
                  int max_volume, int stepped)
{
    if (rate < 8000 || rate > 192000 || max_volume < 1) {
        loudness_init(l);
        return;
    }
    if (mode < 0 || mode >= LOUDNESS_MODES) mode = 0;
    if (volume < 0) volume = 0;
    if (volume > max_volume) volume = max_volume;
    if (l->rate == rate && l->mode == mode && l->volume == volume &&
        l->max_volume == max_volume && l->stepped == stepped)
        return;
    if (l->rate != rate) {
        loudness_init(l);
        l->rate = rate;
        l->low_a = pole(110, rate);
        l->high_a = pole(5500 < rate * 0.45 ? 5500 : rate * 0.45, rate);
    }
    l->mode = mode;
    l->volume = volume;
    l->max_volume = max_volume;
    l->stepped = stepped;

    /* Relative attenuation only: no compensation at -12 dB or louder,
     * full compensation at -48 dB or quieter. Smoothstep avoids a corner
     * where the curve reaches either end. */
    double db = volume == 0 ? -60 : stepped ? -3.0 * (max_volume - volume)
                                         : 20 * eq_ln((double)volume / max_volume) / LN10;
    double t = (-12 - db) / 36;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    t = t * t * (3 - 2 * t);
    double bass_db = (mode == 2 ? 5.0 : mode == 1 ? 3.0 : 0) * t;
    double treble_db = (mode == 2 ? 1.5 : mode == 1 ? 0.75 : 0) * t;
    double bass = eq_exp(LN10 * bass_db / 20) - 1;
    double treble = eq_exp(LN10 * treble_db / 20) - 1;
    /* The low pass has unit L1 gain; the complementary high pass is bounded
     * by 2. Reserve headroom for both, including transients. Interpolating
     * these three weights together preserves the bound during a change. */
    double dry = 1 / (1 + bass + 2 * treble);
    float wd = (float)dry, wl = (float)(bass * dry), wh = (float)(treble * dry);
    if (wd != l->want_dry || wl != l->want_low || wh != l->want_high) {
        if (l->dry == 1 && l->low == 0 && l->high == 0)
            loudness_reset(l);
        l->start_dry = l->dry;
        l->start_low = l->low;
        l->start_high = l->high;
        l->want_dry = wd;
        l->want_low = wl;
        l->want_high = wh;
        l->ramp_frames = l->ramp_left = rate * 180 / 1000;
        l->inv_ramp = 1.0f / l->ramp_frames;
    }
}

int loudness_active(const loudness_t *l)
{
    return l->dry != 1 || l->low != 0 || l->high != 0 ||
           l->want_dry != 1 || l->want_low != 0 || l->want_high != 0;
}

void loudness_process(loudness_t *l, float *buf, unsigned frames)
{
    float dry = l->dry, low = l->low, high = l->high;
    for (unsigned n = 0; n < frames; n++) {
        if (l->ramp_left) {
            float t = (l->ramp_frames - --l->ramp_left) * l->inv_ramp;
            t = t * t * (3 - 2 * t);
            dry = l->start_dry + t * (l->want_dry - l->start_dry);
            low = l->start_low + t * (l->want_low - l->start_low);
            high = l->start_high + t * (l->want_high - l->start_high);
            if (!l->ramp_left) {
                dry = l->want_dry;
                low = l->want_low;
                high = l->want_high;
            }
        }
        for (int ch = 0; ch < 2; ch++) {
            float x = buf[2 * n + ch];
            l->lp[ch] += l->low_a * (x - l->lp[ch]);
            l->hp_lp[ch] += l->high_a * (x - l->hp_lp[ch]);
            buf[2 * n + ch] = dry * x + low * l->lp[ch] + high * (x - l->hp_lp[ch]);
        }
    }
    l->dry = dry;
    l->low = low;
    l->high = high;
    if (dry == 1 && low == 0 && high == 0)
        loudness_reset(l);
    for (int ch = 0; ch < 2; ch++) {
        if (l->lp[ch] < 1e-15f && l->lp[ch] > -1e-15f) l->lp[ch] = 0;
        if (l->hp_lp[ch] < 1e-15f && l->hp_lp[ch] > -1e-15f) l->hp_lp[ch] = 0;
    }
}
