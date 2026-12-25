/* Crossfeed for headphones: a little of each channel, low-passed, goes to
 * the other ear, as when speakers are heard from in front.
 *
 * Model (per channel, x this side, y the other):
 *     out = S x + S G (x - LP(x) + LP(y)),   S = 1 / (1 + G)
 * LP is a one-pole low-pass at XF_FC Hz; its phase gives the crossed sound
 * about 1 / (2 pi XF_FC) = 0.23 ms of delay at low frequencies, near the
 * time between the ears, so there is no separate delay line. G sets how much
 * crosses: below XF_FC the far ear gets the near ear's level less the
 * separation of the level (Low 12 dB, Medium 9 dB, High 6 dB); above it the
 * direct sound comes back to full level, so a hard-panned sound keeps its
 * treble. Sound in both channels (L = R) passes unchanged, bit for bit: the
 * two low-passes cancel and S + S G is exactly 1 in Q15.
 *
 * Fixed point on interleaved stereo 32-bit samples (pcm.h), in place: held as 28-bit, the
 * low-pass coefficient Q30, gains Q15, 64-bit products. Off by default; off
 * leaves the buffer untouched. Turning it on, off or to another level fades
 * between dry and crossfed over XF_RAMP_MS (a change of level fades out and
 * back in), so a change while playing does not click. No allocation. */
#ifndef PLAYER_CROSSFEED_H
#define PLAYER_CROSSFEED_H

#include <stdint.h>

#define XF_LEVELS 4          /* Off, Low, Medium, High */
#define XF_FC 700            /* Hz */
#define XF_RAMP_MS 20
#define XF_ONE 32768         /* full crossfeed, Q15 */

/* Separation at low frequencies per level, tenths of a dB (0: off). */
extern const int xf_sep_db10[XF_LEVELS];

typedef struct {
    unsigned rate;
    int level;               /* the level being played (0: dry) */
    int target;              /* the level asked for */
    int mix;                 /* share of the crossfed signal, 0..XF_ONE */
    int step;                /* mix change per frame */
    int32_t a;               /* low-pass: 1 - e^(-2 pi fc / rate), Q30 */
    int32_t s, sg;           /* S and S G, Q15; s + sg = XF_ONE */
    int32_t lp[2];           /* low-pass state per channel, Q12 */
} xf_t;

void xf_init(xf_t *x);
/* The level to go to (clamped 0..XF_LEVELS-1), and the track's rate. A new
 * rate keeps the level and the state. */
void xf_set(xf_t *x, int level, unsigned rate);
/* A new track or a seek: clears the low-pass state. */
void xf_reset(xf_t *x);
/* 1 while it changes samples (crossfeed on, or fading). */
int xf_active(const xf_t *x);
void xf_process(xf_t *x, int32_t *buf, unsigned frames);

#endif
