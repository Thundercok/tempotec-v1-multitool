#include "engine.h"

#include <pthread.h>
#include <string.h>

#include "audio.h"
#include "decode.h"
#include "library.h"

#define CHUNK 1024   /* frames per decode call */

enum { REQ_NONE, REQ_OPEN, REQ_HALT };

static pthread_t thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;

/* Shared with the UI thread; all guarded by mu. */
static eng_state_t st = ENG_STOPPED;
static int req = REQ_NONE;
static int quit;
static int volume = 10;
static int finished;
static char pending[LIB_PATH];
static unsigned long long pos_frames;
static unsigned long long length_frames;
static unsigned rate;

/* Owned by the engine thread only. */
static dec_t *dec;
static int16_t in_buf[CHUNK * 2];
static int16_t out_buf[CHUNK * 2];

static void close_dec(void)
{
    dec_close(dec);
    dec = NULL;
}

static void *run(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (!quit && req == REQ_NONE && st != ENG_PLAYING)
            pthread_cond_wait(&cv, &mu);
        if (quit) {
            pthread_mutex_unlock(&mu);
            break;
        }

        if (req == REQ_HALT) {
            req = REQ_NONE;
            st = ENG_STOPPED;
            pos_frames = length_frames = 0;
            rate = 0;
            pthread_mutex_unlock(&mu);
            close_dec();
            continue;
        }

        if (req == REQ_OPEN) {
            char path[LIB_PATH];
            memcpy(path, pending, sizeof path);
            req = REQ_NONE;
            pthread_mutex_unlock(&mu);

            close_dec();
            int ok = dec_open(&dec, path) == 0;

            pthread_mutex_lock(&mu);
            if (ok) {
                rate = dec_rate(dec);
                length_frames = dec_length_frames(dec);
                pos_frames = 0;
                st = ENG_PLAYING;
            } else {
                st = ENG_STOPPED;
                finished = 1;
            }
            pthread_mutex_unlock(&mu);
            continue;
        }

        /* Playing, and no request: decode and output one chunk. */
        int vol = volume;
        pthread_mutex_unlock(&mu);

        if (!dec) {
            pthread_mutex_lock(&mu);
            st = ENG_STOPPED;
            finished = 1;
            pthread_mutex_unlock(&mu);
            continue;
        }

        long n = dec_read(dec, in_buf, CHUNK);
        if (n <= 0) {
            close_dec();
            pthread_mutex_lock(&mu);
            st = ENG_STOPPED;
            finished = 1;
            pthread_mutex_unlock(&mu);
            continue;
        }

        /* Mono is played on both sides; volume is a linear step count. */
        unsigned ch = dec_channels(dec);
        for (long i = 0; i < n; i++) {
            int l = in_buf[i * ch];
            int r = ch == 2 ? in_buf[i * 2 + 1] : l;
            out_buf[i * 2] = (int16_t)(l * vol / VOL_MAX);
            out_buf[i * 2 + 1] = (int16_t)(r * vol / VOL_MAX);
        }

        if (audio_open(dec_rate(dec), 2) != 0 || audio_write(out_buf, (unsigned)n) != 0) {
            close_dec();
            pthread_mutex_lock(&mu);
            st = ENG_STOPPED;
            finished = 1;
            pthread_mutex_unlock(&mu);
            continue;
        }

        pthread_mutex_lock(&mu);
        pos_frames += (unsigned long long)n;
        pthread_mutex_unlock(&mu);
    }
    close_dec();
    audio_close();
    return NULL;
}

int engine_start(int v)
{
    pthread_mutex_lock(&mu);
    volume = v < 0 ? 0 : (v > VOL_MAX ? VOL_MAX : v);
    quit = 0;
    pthread_mutex_unlock(&mu);
    return pthread_create(&thread, NULL, run, NULL) == 0 ? 0 : -1;
}

void engine_shutdown(void)
{
    pthread_mutex_lock(&mu);
    quit = 1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    pthread_join(thread, NULL);
}

int engine_play(const char *path)
{
    if (strlen(path) >= sizeof pending)
        return -1;
    pthread_mutex_lock(&mu);
    strcpy(pending, path);
    req = REQ_OPEN;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    return 0;
}

void engine_toggle_pause(void)
{
    pthread_mutex_lock(&mu);
    if (st == ENG_PLAYING)
        st = ENG_PAUSED;
    else if (st == ENG_PAUSED)
        st = ENG_PLAYING;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

void engine_halt(void)
{
    pthread_mutex_lock(&mu);
    req = REQ_HALT;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

eng_state_t engine_state(void)
{
    pthread_mutex_lock(&mu);
    eng_state_t s = st;
    pthread_mutex_unlock(&mu);
    return s;
}

unsigned long long engine_elapsed_ms(void)
{
    pthread_mutex_lock(&mu);
    unsigned long long ms = rate ? pos_frames * 1000ull / rate : 0;
    pthread_mutex_unlock(&mu);
    return ms;
}

unsigned long long engine_length_ms(void)
{
    pthread_mutex_lock(&mu);
    unsigned long long ms = rate ? length_frames * 1000ull / rate : 0;
    pthread_mutex_unlock(&mu);
    return ms;
}

void engine_set_volume(int v)
{
    pthread_mutex_lock(&mu);
    volume = v < 0 ? 0 : (v > VOL_MAX ? VOL_MAX : v);
    pthread_mutex_unlock(&mu);
}

int engine_volume(void)
{
    pthread_mutex_lock(&mu);
    int v = volume;
    pthread_mutex_unlock(&mu);
    return v;
}

int engine_finished(void)
{
    pthread_mutex_lock(&mu);
    int f = finished;
    finished = 0;
    pthread_mutex_unlock(&mu);
    return f;
}
