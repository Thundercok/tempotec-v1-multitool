/*
 * tempo.h — Pitch-preserving time-scale modification (WSOLA) for practice mode.
 *
 * Supports 0.75x (75%) slow practice and 1.25x (125%) fast podcast/mix playback
 * without altering musical pitch. At 100% speed, processing is a bit-exact bypass.
 * Zero heap allocation; pure C99 integer DSP suited for the 1 GHz MIPS32r2 X1600E.
 */
#ifndef PLAYER_TEMPO_H
#define PLAYER_TEMPO_H

#include <stdint.h>

#define TEMPO_MIN_PCT  50
#define TEMPO_MAX_PCT  200
#define TEMPO_WIN_MAX  1024  /* stereo frames per analysis window (~23 ms at 44.1 kHz) */
#define TEMPO_OV_MAX   512   /* 50% overlap-add region */
#define TEMPO_TOL_MAX  128   /* +/- correlation search range */
#define TEMPO_IN_CAP   4096  /* stereo frames buffered on input */
#define TEMPO_OUT_CAP  4096  /* stereo frames buffered on output */

typedef struct {
    int speed_pct;           /* 75, 100, 125 (clamped to TEMPO_MIN_PCT..TEMPO_MAX_PCT) */
    unsigned rate;           /* sample rate in Hz */
    int win;                 /* active window size (even, <= TEMPO_WIN_MAX) */
    int ov;                  /* overlap = win / 2 */
    int tol;                 /* search range (<= TEMPO_TOL_MAX) */

    int16_t in_buf[TEMPO_IN_CAP * 2];
    int in_len;              /* stereo frames currently in in_buf */

    int16_t out_buf[TEMPO_OUT_CAP * 2];
    int out_head;
    int out_len;

    int16_t tail[TEMPO_OV_MAX * 2]; /* natural continuation of previous grain */
    int has_tail;

    double pos_frac;         /* fractional input frame advancement */
} tempo_t;

/* Initialize state at 100% (bypass) and 44100 Hz. */
void tempo_init(tempo_t *t);

/* Reset internal FIFOs on track open or seek (keeps configured speed_pct). */
void tempo_reset(tempo_t *t);

/* Configure playback speed percentage (clamped 50..200) and sample rate. */
void tempo_setup(tempo_t *t, int speed_pct, unsigned rate_hz);

/* Returns 1 when time-stretching is active (speed_pct != 100), 0 on bypass. */
int tempo_active(const tempo_t *t);

/* Feed `in_frames` interleaved stereo S16 frames and drain up to `max_out`
 * stretched stereo S16 frames into `out`. Returns frames written to `out`.
 * At speed_pct == 100, copies input directly into output (bit-exact bypass). */
unsigned tempo_process(tempo_t *t, const int16_t *in, unsigned in_frames,
                       int16_t *out, unsigned max_out);

/* Drain any remaining buffered output frames without feeding new input. */
unsigned tempo_drain(tempo_t *t, int16_t *out, unsigned max_out);

/* Snap arbitrary percentage to the nearest V1 practice preset (75, 100, 125). */
int tempo_snap_preset(int pct);

#endif /* PLAYER_TEMPO_H */
