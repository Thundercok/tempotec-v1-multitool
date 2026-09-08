#include "chime.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

#include "audio.h"

#define RATE 48000u
#define CHUNK 960u                 /* 20 ms */
#define FULL 7000.0f               /* -13 dB for the loudest one */
#define MOST 14000.0f              /* and -7 dB for all together */
#define FADE_S 0.09f
#define LONG_S 0.5f

void chime_hit(chime_t *c, unsigned rate, int note, float loud, float pan, int delay_ms)
{
    static const uint8_t semi[5] = { 0, 2, 4, 7, 9 };
    int at = 0;
    for (int i = 0; i < CHIME_VOICES; i++)       /* a free one, or the oldest */
        if (c->v[i].wait + c->v[i].left < c->v[at].wait + c->v[at].left)
            at = i;
    if (note < 0)
        note = 0;
    if (note > 24)
        note = 24;
    float w = 6.2831853f * 261.63f * powf(2.0f, (float)(note / 5) + (float)semi[note % 5] / 12.0f) / (float)rate;
    float r = expf(-1.0f / (FADE_S * (float)rate));
    c->v[at].c = 2.0f * r * cosf(w);
    c->v[at].r2 = r * r;
    c->v[at].a = r * sinf(w);                    /* a sine that starts at 0 and fades */
    c->v[at].b = 0;
    c->v[at].l = FULL * loud * (pan > 0 ? 1.0f - pan : 1.0f);
    c->v[at].r = FULL * loud * (pan < 0 ? 1.0f + pan : 1.0f);
    c->v[at].wait = (int)(rate / 1000u) * delay_ms;
    c->v[at].left = (int)(LONG_S * (float)rate);
}

static int16_t held(float x)
{
    return (int16_t)(x > MOST ? MOST : x < -MOST ? -MOST : x);
}

void chime_fill(chime_t *c, int16_t *st, unsigned n)
{
    float mix[2 * CHUNK];
    while (n) {
        unsigned m = n < CHUNK ? n : CHUNK;
        memset(mix, 0, sizeof(float) * 2 * m);
        for (int i = 0; i < CHIME_VOICES; i++) {
            unsigned k = 0;
            if (c->v[i].wait > 0) {
                k = (unsigned)c->v[i].wait < m ? (unsigned)c->v[i].wait : m;
                c->v[i].wait -= (int)k;
            }
            float a = c->v[i].a, b = c->v[i].b;
            int left = c->v[i].left;
            for (; k < m && left > 0; k++, left--) {
                float next = c->v[i].c * a - c->v[i].r2 * b;
                mix[2 * k] += b * c->v[i].l;
                mix[2 * k + 1] += b * c->v[i].r;
                b = a;
                a = next;
            }
            c->v[i].a = a;
            c->v[i].b = b;
            c->v[i].left = left;
        }
        for (unsigned k = 0; k < 2 * m; k++)
            st[k] = held(mix[k]);
        st += 2 * m;
        n -= m;
    }
}

static pthread_t thr;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static chime_t bell;
static int alive, stop;

static void *ring(void *arg)
{
    (void)arg;
    int16_t st[2 * CHUNK];
    for (;;) {
        pthread_mutex_lock(&mu);
        int end = stop;
        chime_fill(&bell, st, CHUNK);
        pthread_mutex_unlock(&mu);
        if (end || audio_write(st, CHUNK) != 0)
            return NULL;
    }
}

int chime_start(void)
{
    if (alive)
        return 0;
    if (audio_open(RATE, 2) != 0)
        return -1;
    memset(&bell, 0, sizeof bell);
    stop = 0;
    if (pthread_create(&thr, NULL, ring, NULL) != 0) {
        audio_close();
        return -1;
    }
    alive = 1;
    return 0;
}

void chime_play(int note, float loud, float pan, int delay_ms)
{
    if (!alive)
        return;
    pthread_mutex_lock(&mu);
    chime_hit(&bell, RATE, note, loud, pan, delay_ms);
    pthread_mutex_unlock(&mu);
}

void chime_stop(void)
{
    if (!alive)
        return;
    pthread_mutex_lock(&mu);
    stop = 1;
    pthread_mutex_unlock(&mu);
    pthread_join(thr, NULL);
    alive = 0;
    audio_close();
}

int chime_on(void)
{
    return alive;
}
