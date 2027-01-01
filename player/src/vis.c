#include "vis.h"

#include <pthread.h>
#include <string.h>

#include "eq.h"

#define PI 3.14159265358979323846
#define LOG10_E 0.43429448190325182765

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int16_t ring[VIS_N];
static unsigned wpos, fill;            /* next write; samples held (<= VIS_N) */
static unsigned ring_rate;             /* rate of the ring, after decimation */
static unsigned in_rate;               /* rate fed */
static int dec, dec_n;                 /* decimation factor, samples summed */
static int dec_shift;                  /* dec is 1 << this */
static int32_t dec_acc;
static vis_meter_t met;
static int rail_run[2];

static int16_t cos_q15[VIS_N / 2], sin_q15[VIS_N / 2];
static int16_t hann_q15[VIS_N];
static double hann_pow;                /* sum of w^2, w in 0..1 */
static int ready;

void vis_init(void)
{
    if (ready)
        return;
    for (int k = 0; k < VIS_N / 2; k++) {
        double a = 2 * PI * k / VIS_N;           /* 0 .. pi */
        cos_q15[k] = (int16_t)(eq_cos(a) * 32767 + (eq_cos(a) < 0 ? -0.5 : 0.5));
        sin_q15[k] = (int16_t)(eq_sin(a) * 32767 + 0.5);
    }
    hann_pow = 0;
    for (int i = 0; i < VIS_N; i++) {
        double a = 2 * PI * i / VIS_N;           /* periodic Hann */
        double c = a <= PI ? eq_cos(a) : eq_cos(2 * PI - a);
        double w = 0.5 - 0.5 * c;
        hann_q15[i] = (int16_t)(w * 32767 + 0.5);
        double wq = hann_q15[i] / 32767.0;
        hann_pow += wq * wq;
    }
    ready = 1;
}

static int16_t sring[2][VIS_N];                   /* L and R, same positions as ring */
static int32_t dec_c[2];
static volatile int looked = 1;                   /* vis_look */

static void clear_ring(void)                     /* the sound held, not the meters */
{
    memset(ring, 0, sizeof ring);
    memset(sring, 0, sizeof sring);
    dec_c[0] = dec_c[1] = 0;
    wpos = fill = 0;
    dec_n = 0;
    dec_acc = 0;
}

static void clear_locked(void)
{
    clear_ring();
    memset(&met, 0, sizeof met);
    rail_run[0] = rail_run[1] = 0;
}

void vis_clear(void)
{
    pthread_mutex_lock(&mu);
    clear_locked();
    pthread_mutex_unlock(&mu);
}

void vis_feed(const int16_t *buf, unsigned frames, unsigned rate)
{
    if (!rate || pthread_mutex_trylock(&mu) != 0)
        return;                                   /* never wait in the audio path */
    if (!looked) {                                /* it just went dark: the ring stays empty */
        pthread_mutex_unlock(&mu);
        return;
    }
    if (rate != in_rate) {
        clear_locked();
        in_rate = rate;
        dec_shift = rate > 96000 ? 2 : rate > 48000 ? 1 : 0;
        dec = 1 << dec_shift;
        ring_rate = rate / (unsigned)dec;
    }
    for (unsigned i = 0; i < frames; i++) {
        int l = buf[i * 2], r = buf[i * 2 + 1];
        int v[2] = {l, r};
        for (int c = 0; c < 2; c++) {
            int a = v[c] < 0 ? -v[c] : v[c];
            if (a > met.peak[c])
                met.peak[c] = a;
            met.sumsq[c] += (int64_t)v[c] * v[c];
            if (v[c] >= 32767 || v[c] <= -32768) {
                if (++rail_run[c] >= 3)
                    met.over[c] = 1;
            } else {
                rail_run[c] = 0;
            }
        }
        dec_acc += l + r;
        dec_c[0] += l;
        dec_c[1] += r;
        if (++dec_n == dec) {                     /* shifts: a division takes the V1 longer than the rest */
            ring[wpos] = (int16_t)(dec_acc >> (1 + dec_shift));
            sring[0][wpos] = (int16_t)(dec_c[0] >> dec_shift);
            sring[1][wpos] = (int16_t)(dec_c[1] >> dec_shift);
            dec_c[0] = dec_c[1] = 0;
            wpos = (wpos + 1) & (VIS_N - 1);
            if (fill < VIS_N)
                fill++;
            dec_n = 0;
            dec_acc = 0;
        }
    }
    met.frames += frames;
    pthread_mutex_unlock(&mu);
}

void vis_look(int on)
{
    if (on == looked)
        return;
    pthread_mutex_lock(&mu);
    if (!on)
        clear_ring();                             /* it would be old when somebody looks again */
    looked = on;
    pthread_mutex_unlock(&mu);
}

int vis_looked(void) { return looked; }

void vis_loud(const int32_t *buf, unsigned frames, unsigned rate)
{
    if (!rate || pthread_mutex_trylock(&mu) != 0)
        return;
    int64_t l = 0, r = 0;
    unsigned n = 0;
    for (unsigned i = 0; i < frames; i += 8, n++) {
        int32_t x = buf[i * 2] >> 16, y = buf[i * 2 + 1] >> 16;
        l += x * x;
        r += y * y;
    }
    met.sumsq[0] += l;
    met.sumsq[1] += r;
    met.frames += n;
    pthread_mutex_unlock(&mu);
}

int vis_snapshot(int16_t out[VIS_N], unsigned *rate)
{
    pthread_mutex_lock(&mu);
    unsigned first = VIS_N - wpos;
    memcpy(out, ring + wpos, first * sizeof *out);
    memcpy(out + first, ring, wpos * sizeof *out);
    int n = (int)fill;
    *rate = ring_rate;
    pthread_mutex_unlock(&mu);
    return n;
}

int vis_scope(int16_t l[VIS_N], int16_t r[VIS_N], unsigned *rate)
{
    pthread_mutex_lock(&mu);
    unsigned first = VIS_N - wpos;
    memcpy(l, sring[0] + wpos, first * sizeof *l);
    memcpy(l + first, sring[0], wpos * sizeof *l);
    memcpy(r, sring[1] + wpos, first * sizeof *r);
    memcpy(r + first, sring[1], wpos * sizeof *r);
    int n = (int)fill;
    *rate = ring_rate;
    pthread_mutex_unlock(&mu);
    return n;
}

void vis_meters(vis_meter_t *m)
{
    pthread_mutex_lock(&mu);
    *m = met;
    memset(&met, 0, sizeof met);
    pthread_mutex_unlock(&mu);
}

unsigned vis_band_hz(int k)
{
    /* 1000 x 2^((k - 10) / 2), rounded; whole octaves exact (62.5 -> 63). */
    int e = k - 10;
    double f = 1000;
    if (e & 1) {
        f *= 1.41421356237309504880;
        e--;
    }
    for (; e > 0; e -= 2)
        f *= 2;
    for (; e < 0; e += 2)
        f /= 2;
    return (unsigned)(f + 0.5);
}

static unsigned bitrev(unsigned x, int bits)
{
    unsigned r = 0;
    for (int i = 0; i < bits; i++) {
        r = (r << 1) | (x & 1);
        x >>= 1;
    }
    return r;
}

static void fft(int32_t *re, int32_t *im, int bits)
{
    const unsigned n = 1u << bits;
    vis_init();
    for (unsigned i = 0; i < n; i++) {
        unsigned j = bitrev(i, bits);
        if (j > i) {
            int32_t t = re[i];
            re[i] = re[j];
            re[j] = t;
            t = im[i];
            im[i] = im[j];
            im[j] = t;
        }
    }
    for (unsigned len = 2; len <= n; len <<= 1) {
        unsigned half = len / 2, step = VIS_N / len;
        for (unsigned i = 0; i < n; i += len) {
            for (unsigned k = 0; k < half; k++) {
                int64_t c = cos_q15[k * step], s = sin_q15[k * step];   /* e^(-j 2 pi k / len) */
                unsigned a = i + k, b = a + half;
                int32_t tr = (int32_t)((re[b] * c + im[b] * s + (1 << 14)) >> 15);
                int32_t ti = (int32_t)((im[b] * c - re[b] * s + (1 << 14)) >> 15);
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
        }
    }
}

void vis_fft(int32_t *re, int32_t *im) { fft(re, im, VIS_LOG2N); }

int vis_db10(double p)
{
    if (p <= 0)
        return -2000;
    double d = 100 * LOG10_E * eq_ln(p);
    if (d < -2000)
        return -2000;
    return (int)(d < 0 ? d - 0.5 : d + 0.5);
}

void vis_spectrum(const int16_t *x, unsigned rate, int db10[VIS_BANDS])
{
    static int32_t re[VIS_N / 2], im[VIS_N / 2];
    const int m = VIS_N / 2;
    vis_init();
    /* Real sound: the even samples and the odd ones as one complex signal of half the
     * length, which costs less than half. 4 more bits, so the halving below loses nothing. */
    for (int i = 0; i < m; i++) {
        re[i] = (int32_t)(((int32_t)x[2 * i] * hann_q15[2 * i] + (1 << 10)) >> 11);
        im[i] = (int32_t)(((int32_t)x[2 * i + 1] * hann_q15[2 * i + 1] + (1 << 10)) >> 11);
    }
    fft(re, im, VIS_LOG2N - 1);
    /* A full-scale sine (amplitude 32768): its power over the positive bins
     * is A^2 / 4 x N x sum(w^2). */
    double ref = 32768.0 * 32768.0 / 4 * VIS_N * hann_pow;
    double df = rate ? (double)rate / VIS_N : 1;
    for (int k = 0; k < VIS_BANDS; k++) {
        double fc = vis_band_hz(k);
        double lo = fc / 1.18920711500272106672, hi = fc * 1.18920711500272106672;   /* 2^(1/4) */
        if (!rate || lo >= rate / 2.0) {
            db10[k] = VIS_DB_NONE;
            continue;
        }
        int b0 = (int)(lo / df) + 1, b1 = (int)(hi / df);
        if (b1 >= VIS_N / 2)
            b1 = VIS_N / 2 - 1;
        if (b0 > b1) {                       /* narrower than a bin: the nearest */
            b0 = b1 = (int)(fc / df + 0.5);
            if (b0 < 1)
                b0 = b1 = 1;
        }
        int64_t p = 0;               /* Parseval: at most 32768^2 x N^2 / 4 */
        for (int b = b0; b <= b1; b++) {     /* taken apart again: X = E + O e^(-j 2 pi b / N) */
            int32_t er = (re[b] + re[m - b]) >> 1, ei = (im[b] - im[m - b]) >> 1;
            int32_t or = (im[b] + im[m - b]) >> 1, oi = (re[m - b] - re[b]) >> 1;
            int64_t c = cos_q15[b], s = sin_q15[b];
            int64_t xr = (er + ((or * c + oi * s) >> 15)) >> 4, xi = (ei + ((oi * c - or * s) >> 15)) >> 4;
            p += xr * xr + xi * xi;
        }
        db10[k] = vis_db10((double)p / ref);
    }
}
