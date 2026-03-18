#include "engine.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "decode.h"
#include "library.h"

#define CHUNK 1024   /* frames per decode call */

enum { REQ_NONE, REQ_OPEN, REQ_HALT, REQ_SEEK };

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
static unsigned long long pending_ms;   /* REQ_OPEN: start there; REQ_SEEK: go there */
static unsigned long long pos_frames;
static unsigned long long length_frames;
static unsigned rate;
static char next_path[LIB_PATH];   /* track to play after this one */
static int next_set;
static int advanced;               /* 1 after the engine moved to next_path */
static int tone_mode;              /* PLAYER_TONE=1: test tone instead of files */
static unsigned long long tone_phase;

/* Owned by the engine thread only. The next track is opened ahead of time so
 * the switch at the end of a track does not wait for the file. */
static dec_t *dec;
static dec_t *next_dec;
static char next_dec_path[LIB_PATH];
static int16_t in_buf[CHUNK * 2];
static int16_t out_buf[CHUNK * 2];

static void close_dec(void)
{
    if (dec)
        dec_close(dec);
    dec = NULL;
}

/* Keeps next_dec open on the track engine_set_next() asked for. */
static void preopen_next(void)
{
    char path[LIB_PATH];
    pthread_mutex_lock(&mu);
    int want = next_set;
    if (want)
        memcpy(path, next_path, sizeof path);
    pthread_mutex_unlock(&mu);

    if (!want) {
        if (next_dec)
            dec_close(next_dec);
        next_dec = NULL;
        next_dec_path[0] = '\0';
        return;
    }
    if (strcmp(next_dec_path, path) == 0)
        return;                       /* already open, or it failed before */
    if (next_dec)
        dec_close(next_dec);
    next_dec = NULL;
    if (dec_open(&next_dec, path) != 0)
        next_dec = NULL;
    memcpy(next_dec_path, path, sizeof next_dec_path);
}

/* Drops the preopened track when playback stops. */
static void preopen_next_stop(void)
{
    if (next_dec)
        dec_close(next_dec);
    next_dec = NULL;
    next_dec_path[0] = '\0';
}

/* At the end of a track: switch to the preopened one. 0 if there is none. */
static int advance_to_next(void)
{
    if (!next_dec)
        return 0;
    close_dec();
    dec = next_dec;
    next_dec = NULL;
    next_dec_path[0] = '\0';
    pthread_mutex_lock(&mu);
    rate = dec_rate(dec);
    length_frames = dec_length_frames(dec);
    pos_frames = 0;
    advanced = 1;
    pthread_mutex_unlock(&mu);
    return 1;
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
            preopen_next_stop();
            continue;
        }

        if (req == REQ_SEEK) {
            unsigned long long ms = pending_ms;
            req = REQ_NONE;
            unsigned r = rate;
            pthread_mutex_unlock(&mu);
            unsigned long long at = (unsigned long long)-1;
            if (dec && r)
                at = dec_seek(dec, ms * r / 1000);
            pthread_mutex_lock(&mu);
            if (at != (unsigned long long)-1)
                pos_frames = at;
            pthread_mutex_unlock(&mu);
            continue;
        }

        if (req == REQ_OPEN) {
            char path[LIB_PATH];
            memcpy(path, pending, sizeof path);
            unsigned long long start_ms = pending_ms;
            req = REQ_NONE;
            pthread_mutex_unlock(&mu);

            close_dec();
            int ok = tone_mode ? 1 : dec_open(&dec, path) == 0;
            unsigned long long start = 0;
            if (ok && !tone_mode && start_ms) {
                unsigned long long at = dec_seek(dec, start_ms * dec_rate(dec) / 1000);
                if (at != (unsigned long long)-1)
                    start = at;
            }

            pthread_mutex_lock(&mu);
            if (ok) {
                rate = tone_mode ? 44100 : dec_rate(dec);
                length_frames = tone_mode ? 0 : dec_length_frames(dec);
                pos_frames = start;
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
        /* DAC volume when available; samples stay untouched (full quality). */
        if (audio_set_volume(vol, VOL_MAX))
            vol = VOL_MAX;

        if (tone_mode) {
            /* Test mode (PLAYER_TONE=1): a 440 Hz square wave, no file, no decoder. */
            for (int i = 0; i < CHUNK; i++) {
                int v = ((tone_phase++ / 50) & 1) ? 8000 : -8000;
                out_buf[i * 2] = (int16_t)(v * vol / VOL_MAX);
                out_buf[i * 2 + 1] = out_buf[i * 2];
            }
            if (audio_open(44100, 2) != 0 || audio_write(out_buf, CHUNK) != 0) {
                pthread_mutex_lock(&mu);
                st = ENG_STOPPED;
                finished = 1;
                pthread_mutex_unlock(&mu);
                continue;
            }
            pthread_mutex_lock(&mu);
            pos_frames += CHUNK;
            pthread_mutex_unlock(&mu);
            continue;
        }

        if (!dec) {
            pthread_mutex_lock(&mu);
            st = ENG_STOPPED;
            finished = 1;
            pthread_mutex_unlock(&mu);
            continue;
        }

        preopen_next();
        long n = dec_read(dec, in_buf, CHUNK);
        if (n <= 0) {
            if (advance_to_next())
                continue;             /* keeps playing, no gap */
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
    preopen_next_stop();
    audio_close();
    return NULL;
}

int engine_start(int v)
{
    tone_mode = getenv("PLAYER_TONE") != NULL;
    audio_init();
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
    return engine_play_at(path, 0);
}

int engine_play_at(const char *path, unsigned long long ms)
{
    if (strlen(path) >= sizeof pending)
        return -1;
    pthread_mutex_lock(&mu);
    strcpy(pending, path);
    pending_ms = ms;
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

void engine_seek(unsigned long long ms)
{
    pthread_mutex_lock(&mu);
    if (st != ENG_STOPPED && req == REQ_NONE) {
        pending_ms = ms;
        req = REQ_SEEK;
        if (rate)
            pos_frames = ms * rate / 1000;   /* show the target at once */
        pthread_cond_signal(&cv);
    }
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

unsigned engine_rate(void)
{
    pthread_mutex_lock(&mu);
    unsigned r = rate;
    pthread_mutex_unlock(&mu);
    return r;
}

void engine_set_next(const char *path)
{
    pthread_mutex_lock(&mu);
    next_set = path != NULL && strlen(path) < sizeof next_path;
    if (next_set)
        strcpy(next_path, path);
    pthread_mutex_unlock(&mu);
}

int engine_advanced(void)
{
    pthread_mutex_lock(&mu);
    int a = advanced;
    advanced = 0;
    pthread_mutex_unlock(&mu);
    return a;
}

int engine_finished(void)
{
    pthread_mutex_lock(&mu);
    int f = finished;
    finished = 0;
    pthread_mutex_unlock(&mu);
    return f;
}
