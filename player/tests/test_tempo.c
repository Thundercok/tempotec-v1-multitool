/*
 * test_tempo.c — Unit tests for pitch-preserving WSOLA time-scale modification.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tempo.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int failures = 0;

static void check(int cond, const char *msg)
{
    if (cond) {
        printf("PASS %s\n", msg);
    } else {
        printf("FAIL %s\n", msg);
        failures++;
    }
}

/* Measure dominant frequency of left channel via positive-going zero crossings. */
static double measure_freq_hz(const int16_t *pcm, unsigned frames, unsigned rate)
{
    unsigned crossings = 0;
    unsigned start = frames / 8;
    unsigned end = frames - frames / 8;
    for (unsigned i = start + 1; i < end; i++) {
        if (pcm[(i - 1) * 2] <= 0 && pcm[i * 2] > 0)
            crossings++;
    }
    double dur = (double)(end - start) / (double)rate;
    return dur > 0.0 ? (double)crossings / dur : 0.0;
}

int main(void)
{
    const unsigned rate = 44100u;
    const unsigned in_frames = 44100u; /* 1.00 s of 440 Hz stereo sine */
    int16_t *src = calloc((size_t)in_frames * 2u, sizeof(int16_t));
    int16_t *dst = calloc((size_t)in_frames * 4u, sizeof(int16_t));
    check(src != NULL && dst != NULL, "allocate PCM buffers");
    if (!src || !dst) return 1;

    for (unsigned i = 0; i < in_frames; i++) {
        double v = sin(2.0 * M_PI * 440.0 * (double)i / (double)rate);
        int16_t s = (int16_t)(v * 20000.0);
        src[i * 2] = s;
        src[i * 2 + 1] = s;
    }

    tempo_t t;
    tempo_init(&t);
    check(!tempo_active(&t), "default 1.00x is inactive bypass");

    /* 1. Bit-exact 1.00x bypass */
    unsigned n100 = tempo_process(&t, src, 1024, dst, 2048);
    check(n100 == 1024 && memcmp(src, dst, 1024u * 2u * sizeof(int16_t)) == 0,
          "1.00x speed is bit-exact bypass");

    /* 2. 0.75x Slow Practice: ~1.333x duration, exact 440 Hz pitch */
    tempo_setup(&t, 75, rate);
    check(tempo_active(&t), "0.75x activates WSOLA");
    unsigned out75 = 0;
    for (unsigned off = 0; off < in_frames; off += 1024) {
        unsigned chunk = (in_frames - off < 1024) ? (in_frames - off) : 1024;
        out75 += tempo_process(&t, src + off * 2u, chunk, dst + out75 * 2u, in_frames * 2u - out75);
    }
    out75 += tempo_drain(&t, dst + out75 * 2u, in_frames * 2u - out75);
    double ratio75 = (double)out75 / (double)in_frames;
    double freq75 = measure_freq_hz(dst, out75, rate);
    check(ratio75 > 1.25 && ratio75 < 1.38, "0.75x stretches length to ~1.33x");
    check(fabs(freq75 - 440.0) < 12.0, "0.75x preserves 440 Hz pitch within +/-12 Hz");

    /* 3. 1.25x Fast Podcast/Study: ~0.80x duration, exact 440 Hz pitch */
    tempo_setup(&t, 125, rate);
    unsigned out125 = 0;
    for (unsigned off = 0; off < in_frames; off += 1024) {
        unsigned chunk = (in_frames - off < 1024) ? (in_frames - off) : 1024;
        out125 += tempo_process(&t, src + off * 2u, chunk, dst + out125 * 2u, in_frames * 2u - out125);
    }
    out125 += tempo_drain(&t, dst + out125 * 2u, in_frames * 2u - out125);
    double ratio125 = (double)out125 / (double)in_frames;
    double freq125 = measure_freq_hz(dst, out125, rate);
    check(ratio125 > 0.74 && ratio125 < 0.84, "1.25x compresses length to ~0.80x");
    check(fabs(freq125 - 440.0) < 12.0, "1.25x preserves 440 Hz pitch within +/-12 Hz");

    /* 4. Preset snapping */
    check(tempo_snap_preset(75) == 75 && tempo_snap_preset(100) == 100 && tempo_snap_preset(125) == 125,
          "preset snapping maps 75/100/125 cleanly");

    free(src);
    free(dst);
    printf("tempo: %s\n", failures == 0 ? "all checks OK" : "FAILED");
    return failures ? 1 : 0;
}
