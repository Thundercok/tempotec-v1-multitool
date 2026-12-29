#include "mix.h"

#include <pthread.h>
#include <string.h>

static struct { const uint8_t *pcm; unsigned n; uint64_t at; uint32_t step; int l, r; } c[MIX_CH];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int loudest;

int mix_lump(const uint8_t *d, size_t len, const uint8_t **pcm, unsigned *n, unsigned *rate)
{
    if (len < 8 || d[0] != 3 || d[1] != 0)
        return -1;
    size_t l = (size_t)d[4] | (size_t)d[5] << 8 | (size_t)d[6] << 16 | (size_t)d[7] << 24;
    unsigned r = d[2] | (unsigned)d[3] << 8;
    if (l > len - 8 || l <= 48 || r < 1000)
        return -1;
    *pcm = d + 24;                             /* the first and last 16 are padding */
    *n = (unsigned)(l - 32);
    *rate = r;
    return 0;
}

static void set(int ch, int vol, int sep)
{
    vol = vol < 0 ? 0 : vol > 127 ? 127 : vol;
    sep = sep < 0 ? 0 : sep > 254 ? 254 : sep;
    c[ch].l = (254 - sep) * vol / 127;
    c[ch].r = sep * vol / 127;
}

void mix_start(int ch, const uint8_t *pcm, unsigned n, unsigned rate, int vol, int sep)
{
    if (ch < 0 || ch >= MIX_CH)
        return;
    pthread_mutex_lock(&mu);
    c[ch].pcm = pcm;
    c[ch].n = n;
    c[ch].at = 0;
    c[ch].step = (uint32_t)(((uint64_t)rate << 16) / MIX_RATE);
    set(ch, vol, sep);
    pthread_mutex_unlock(&mu);
}

void mix_params(int ch, int vol, int sep)
{
    if (ch < 0 || ch >= MIX_CH)
        return;
    pthread_mutex_lock(&mu);
    set(ch, vol, sep);
    pthread_mutex_unlock(&mu);
}

void mix_stop(int ch)
{
    if (ch < 0 || ch >= MIX_CH)
        return;
    pthread_mutex_lock(&mu);
    c[ch].pcm = NULL;
    pthread_mutex_unlock(&mu);
}

int mix_playing(int ch)
{
    if (ch < 0 || ch >= MIX_CH)
        return 0;
    pthread_mutex_lock(&mu);
    int on = c[ch].pcm != NULL;
    pthread_mutex_unlock(&mu);
    return on;
}

void mix_render(int16_t *out, unsigned frames)
{
    while (frames) {
        static int32_t s[256 * 2];
        unsigned m = frames < 256 ? frames : 256;
        memset(s, 0, sizeof s);
        pthread_mutex_lock(&mu);
        for (int k = 0; k < MIX_CH; k++) {
            const uint8_t *p = c[k].pcm;
            for (unsigned i = 0; p && i < m; i++) {
                unsigned a = (unsigned)(c[k].at >> 16);
                if (a >= c[k].n) {
                    p = c[k].pcm = NULL;
                    break;
                }
                int v = p[a] - 128, w = a + 1 < c[k].n ? p[a + 1] - 128 : 0;
                int f = (int)(c[k].at >> 8 & 0xFF);
                v = v * 256 + (w - v) * f;             /* 16 bits, straight between samples */
                s[i * 2] += v * c[k].l >> 8;
                s[i * 2 + 1] += v * c[k].r >> 8;
                c[k].at += c[k].step;
            }
        }
        for (unsigned i = 0; i < m * 2; i++) {
            int v = s[i] / 2;                          /* two loud ones fit */
            v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
            out[i] = (int16_t)v;
            v = v < 0 ? -v : v;
            if (v > loudest)
                loudest = v;
        }
        pthread_mutex_unlock(&mu);
        out += m * 2;
        frames -= m;
    }
}

int mix_loudest(void)
{
    pthread_mutex_lock(&mu);
    int v = loudest;
    loudest = 0;
    pthread_mutex_unlock(&mu);
    return v;
}
