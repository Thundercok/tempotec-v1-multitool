/* What is playing, for the eye: a real spectrum and level meters.
 *
 * The engine thread hands every chunk it writes (after the EQ, crossfeed
 * and fade: what the DAC gets) to vis_feed. vis_feed never waits: when the
 * UI holds the lock, that chunk is left out. It keeps
 *   - the last VIS_N samples of (L + R) / 2, brought down to 48 kHz or less
 *     by averaging 2 or 4 samples at 88.2 kHz and up (the spectrum stops at
 *     22-24 kHz anyway);
 *   - per channel since the last vis_meters: the peak, the sum of squares
 *     and whether it reached the rail (3 samples in a row at full scale).
 *
 * The UI reads at its own pace (Now Playing redraws about every 110 ms):
 * vis_snapshot copies the ring, vis_spectrum turns it into VIS_BANDS levels.
 * vis_spectrum: Hann window, 2048-point radix-2 FFT in int32 with Q15
 * twiddles and 64-bit products (no scaling: 32767 x 2048 fits), then the
 * power of the bins in each half-octave band, centred on 1 kHz x 2^((k-10)/2)
 * (31 Hz .. 22.6 kHz). A band narrower than a bin (the lowest ones) takes
 * its nearest bin. dBFS: a full-scale sine reads 0 dB in its band when the
 * band holds its whole main lobe; in a band one bin wide (below about 60 Hz
 * at 44.1/48 kHz) it reads 1.8 to 3.2 dB low, by where it falls between bins.
 * (L + R) / 2: sound only in antiphase does not show.
 *
 * No allocation: the ring, tables and work arrays are static (about 30 KB). */
#ifndef PLAYER_VIS_H
#define PLAYER_VIS_H

#include <stdint.h>

#define VIS_LOG2N 11
#define VIS_N (1 << VIS_LOG2N)
#define VIS_BANDS 20
#define VIS_DB_NONE (-1000)   /* a band above the Nyquist frequency, tenths of dB */

typedef struct {
    unsigned frames;          /* frames counted since the last read */
    int peak[2];              /* largest |sample|, 0..32768 */
    int64_t sumsq[2];         /* sum of sample^2 */
    int over[2];              /* reached full scale (3 in a row) */
} vis_meter_t;

void vis_init(void);
/* Engine thread: interleaved stereo S16 as written to the DAC. */
void vis_feed(const int16_t *buf, unsigned frames, unsigned rate);
/* UI: is a spectrum or a scope on the screen? With 0 the engine calls vis_loud
 * instead, which keeps only how loud it is (sumsq, frames), from every eighth
 * frame: most listening is with the screen off. Starts at 1. */
void vis_look(int on);
int vis_looked(void);
void vis_loud(const int32_t *buf, unsigned frames, unsigned rate);
/* Clears the ring and the meters (a new track, a seek). */
void vis_clear(void);

/* UI: the ring in time order into out (oldest first); *rate gets its rate.
 * Returns how many samples are real (the rest at the start are 0). */
int vis_snapshot(int16_t out[VIS_N], unsigned *rate);
/* UI: like vis_snapshot but L and R apart, for the scope. */
int vis_scope(int16_t l[VIS_N], int16_t r[VIS_N], unsigned *rate);
/* UI: the meters since the last call, then cleared. */
void vis_meters(vis_meter_t *m);

/* Pure, for the UI and tests. */
unsigned vis_band_hz(int k);                  /* band centre, Hz */
void vis_fft(int32_t *re, int32_t *im);       /* VIS_N points, in place */
/* x: VIS_N samples at `rate`. Band levels in tenths of dBFS, VIS_DB_NONE
 * for bands above rate / 2. Not thread-safe (static work arrays). */
void vis_spectrum(const int16_t *x, unsigned rate, int db10[VIS_BANDS]);
/* 10 log10(p), tenths of dB; p <= 0 gives -2000. */
int vis_db10(double p);

#endif
