#include "feed.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "decode.h"
#include "library.h"
#include "tags.h"

#define CHUNK 1024                         /* frames decoded at a time */
#define REFILL (FEED_FRAMES / 4 * 3)       /* full: rest until down to this */
#define WAIT_MS 100

enum { RQ_NONE, RQ_OPEN, RQ_SEEK, RQ_CLOSE, RQ_QUIT };

static pthread_t thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t to_reader = PTHREAD_COND_INITIALIZER;   /* room, or a request */
static pthread_cond_t to_engine = PTHREAD_COND_INITIALIZER;   /* data, or it is done */

/* All below is guarded by mu, except `ring` between w and w + room and `dec`,
 * which only the reader thread touches. */
static int32_t *ring;
static unsigned long long w, r;            /* frames written and read, ever */
static int filling;
static int req;
static char req_path[LIB_PATH];
static unsigned long long req_at;          /* RQ_OPEN: ms, RQ_SEEK: frame */
static long long req_result;
static feed_track_t req_track;

static char cur_path[LIB_PATH];            /* the track coming out now */
static int have;                           /* there is a track */
static int eof;                            /* all of dec is in the ring */
static int read_err;                       /* ...because the card failed, not the file ended */
static char next_path[LIB_PATH];
static int next_set, next_bad;
static int joined;                         /* the ring goes on with next_path... */
static int ahead;                          /* dec is past cur_path, in a later track */
static unsigned long long join_at;         /* ...from this frame */
static feed_track_t join_track;

static dec_t *dec;
static int32_t tmp[CHUNK * 2];

static void describe(const char *path, feed_track_t *t)
{
    tags_t g;
    memset(t, 0, sizeof *t);
    t->rate = dec_rate(dec);
    t->length = dec_length_frames(dec);
    if (tags_read(path, &g) >= 0) {
        t->gain_track = g.rg_track;
        t->gain_album = g.rg_album;
        t->has_track = g.has_rg_track;
        t->has_album = g.has_rg_album;
    }
}

static void drop_dec(void)
{
    if (dec)
        dec_close(dec);
    dec = NULL;
}

/* Decodes into tmp as stereo: mono on both sides, the front pair of more. */
static long decode(void)
{
    unsigned ch = dec_channels(dec);
    long n = dec_read(dec, tmp, ch > 2 ? CHUNK * 2 / ch : CHUNK);
    if (ch == 1) {
        for (long i = n - 1; i >= 0; i--)
            tmp[i * 2] = tmp[i * 2 + 1] = tmp[i];
    } else if (ch > 2) {
        for (long i = 1; i < n; i++) {
            tmp[i * 2] = tmp[(unsigned long)i * ch];
            tmp[i * 2 + 1] = tmp[(unsigned long)i * ch + 1];
        }
    }
    return n;
}

static void empty_ring(void)
{
    w = r = 0;
    joined = 0;
    eof = 0;
    read_err = 0;
    filling = 1;
}

/* Runs a request from the engine. Called and returns with mu held. */
static void serve(void)
{
    char path[LIB_PATH];
    int what = req;
    feed_track_t t;
    unsigned long long at = req_at, got = (unsigned long long)-1;
    int reopen = what == RQ_OPEN || (what == RQ_SEEK && ahead);
    memcpy(path, what == RQ_OPEN ? req_path : cur_path, sizeof path);
    memset(&t, 0, sizeof t);
    pthread_mutex_unlock(&mu);

    int ok = 1;
    if (what == RQ_CLOSE || reopen)
        drop_dec();
    if (reopen && dec_open(&dec, path) != 0) {
        dec = NULL;
        ok = 0;
    }
    if (ok && what == RQ_OPEN) {
        describe(path, &t);
        if (at)
            got = dec_seek(dec, at * t.rate / 1000);
        t.start = got == (unsigned long long)-1 ? 0 : got;
    } else if (ok && what == RQ_SEEK && dec) {
        got = dec_seek(dec, at);
        if (reopen && got == (unsigned long long)-1)
            got = 0;                       /* a fresh decoder is at the start */
    }

    pthread_mutex_lock(&mu);
    if (what == RQ_OPEN) {
        memcpy(cur_path, path, sizeof cur_path);
        req_track = t;
        req_result = ok ? 0 : -1;
    } else {
        req_result = got == (unsigned long long)-1 ? -1 : (long long)got;
    }
    /* A seek that failed without a new decoder plays on from where it is. */
    if (what != RQ_SEEK || reopen || req_result >= 0)
        empty_ring();
    if (what != RQ_SEEK || reopen)
        ahead = 0;
    next_bad = 0;
    have = dec != NULL;
    req = RQ_NONE;
    pthread_cond_broadcast(&to_engine);
}

/* The track is all in the ring: go on with the next one. mu held. */
static void join_next(void)
{
    char path[LIB_PATH];
    feed_track_t t;
    dec_t *old = dec;
    memcpy(path, next_path, sizeof path);
    pthread_mutex_unlock(&mu);
    int ok = dec_open(&dec, path) == 0;
    if (ok)
        describe(path, &t);
    pthread_mutex_lock(&mu);
    int still = next_set && strcmp(next_path, path) == 0;
    if (ok && still && req == RQ_NONE) {
        joined = ahead = 1;
        join_at = w;
        join_track = t;
        eof = 0;
        read_err = 0;
        pthread_mutex_unlock(&mu);
        if (old)
            dec_close(old);
        pthread_mutex_lock(&mu);
    } else {
        if (!ok && still)
            next_bad = 1;
        pthread_mutex_unlock(&mu);
        if (ok)
            dec_close(dec);
        dec = old;
        pthread_mutex_lock(&mu);
    }
    pthread_cond_broadcast(&to_engine);
}

static void *run(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&mu);
    for (;;) {
        if (req == RQ_QUIT)
            break;
        if (req != RQ_NONE) {
            serve();
            continue;
        }
        if (have && eof && !joined && next_set && !next_bad) {
            join_next();
            continue;
        }
        unsigned used = (unsigned)(w - r);
        if (FEED_FRAMES - used < CHUNK)
            filling = 0;
        else if (used <= REFILL)
            filling = 1;
        if (!have || eof || !filling) {
            pthread_cond_wait(&to_reader, &mu);
            continue;
        }
        pthread_mutex_unlock(&mu);
        long n = decode();
        pthread_mutex_lock(&mu);
        if (eof)
            continue;                      /* feed_set_next cut this track off */
        if (n <= 0) {
            eof = 1;
            read_err = n < 0 && dec_read_error(dec);
        } else {
            unsigned at = (unsigned)(w % FEED_FRAMES);
            unsigned a = FEED_FRAMES - at < (unsigned)n ? FEED_FRAMES - at : (unsigned)n;
            memcpy(ring + (size_t)at * 2, tmp, (size_t)a * 2 * sizeof *ring);
            memcpy(ring, tmp + (size_t)a * 2, ((size_t)n - a) * 2 * sizeof *ring);
            w += (unsigned long long)n;
        }
        pthread_cond_signal(&to_engine);
    }
    pthread_mutex_unlock(&mu);
    drop_dec();
    return NULL;
}

int feed_start(void)
{
    if (!ring)
        ring = malloc((size_t)FEED_FRAMES * 2 * sizeof *ring);
    if (!ring)
        return -1;
    pthread_mutex_lock(&mu);
    req = RQ_NONE;
    have = next_set = ahead = 0;
    empty_ring();
    pthread_mutex_unlock(&mu);
    return pthread_create(&thread, NULL, run, NULL) == 0 ? 0 : -1;
}

void feed_stop(void)
{
    pthread_mutex_lock(&mu);
    req = RQ_QUIT;
    pthread_cond_signal(&to_reader);
    pthread_mutex_unlock(&mu);
    pthread_join(thread, NULL);
    free(ring);
    ring = NULL;
}

/* Hands a request over and waits for it. mu held. */
static long long ask(int what)
{
    req = what;
    pthread_cond_signal(&to_reader);
    while (req != RQ_NONE)
        pthread_cond_wait(&to_engine, &mu);
    return req_result;
}

int feed_open(const char *path, unsigned long long ms, feed_track_t *t)
{
    pthread_mutex_lock(&mu);
    strncpy(req_path, path, sizeof req_path - 1);
    req_at = ms;
    int rc = (int)ask(RQ_OPEN);
    *t = req_track;
    pthread_mutex_unlock(&mu);
    return rc;
}

long long feed_seek(unsigned long long frame)
{
    pthread_mutex_lock(&mu);
    req_at = frame;
    long long at = have ? ask(RQ_SEEK) : -1;
    pthread_mutex_unlock(&mu);
    return at;
}

void feed_close(void)
{
    pthread_mutex_lock(&mu);
    if (have)
        (void)ask(RQ_CLOSE);
    pthread_mutex_unlock(&mu);
}

void feed_set_next(const char *path)
{
    pthread_mutex_lock(&mu);
    int want = path != NULL && strlen(path) < sizeof next_path;
    if (want == next_set && (!want || strcmp(path, next_path) == 0)) {
        pthread_mutex_unlock(&mu);
        return;
    }
    next_set = want;
    next_bad = 0;
    if (want)
        strcpy(next_path, path);
    if (joined) {                          /* cut off what came from the old one */
        w = join_at;
        joined = 0;
        eof = 1;
    }
    pthread_cond_signal(&to_reader);
    pthread_cond_broadcast(&to_engine);
    pthread_mutex_unlock(&mu);
}

/* Waits for the reader, at most WAIT_MS; 1 when that ran out. mu held. */
static int wait_data(void)
{
    struct timespec ts;
#ifdef __APPLE__
    ts.tv_sec = 0;
    ts.tv_nsec = WAIT_MS * 1000000L;
    return pthread_cond_timedwait_relative_np(&to_engine, &mu, &ts) == ETIMEDOUT;
#else
    /* A clock set in between only makes this one wait shorter or longer; the
     * reader's signal ends it anyway. */
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += WAIT_MS * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_nsec -= 1000000000L;
        ts.tv_sec++;
    }
    return pthread_cond_timedwait(&to_engine, &mu, &ts) == ETIMEDOUT;
#endif
}

int feed_read(int32_t *buf, unsigned frames, int go_on, feed_track_t *t)
{
    int rc = FEED_WAIT;
    pthread_mutex_lock(&mu);
    for (int late = 0; ; late = wait_data()) {
        unsigned long long end = joined ? join_at : w;
        if (r < end) {
            unsigned n = end - r < frames ? (unsigned)(end - r) : frames;
            unsigned at = (unsigned)(r % FEED_FRAMES);
            unsigned a = FEED_FRAMES - at < n ? FEED_FRAMES - at : n;
            memcpy(buf, ring + (size_t)at * 2, (size_t)a * 2 * sizeof *buf);
            memcpy(buf + (size_t)a * 2, ring, (size_t)(n - a) * 2 * sizeof *buf);
            r += n;
            if (!filling && w - r <= REFILL)
                pthread_cond_signal(&to_reader);
            rc = (int)n;
            break;
        }
        if (joined && go_on) {
            joined = ahead = 0;
            next_set = 0;                  /* used up: the UI names the one after */
            memcpy(cur_path, next_path, sizeof cur_path);
            *t = join_track;
            pthread_cond_signal(&to_reader);
            rc = FEED_NEXT;
            break;
        }
        if (joined || !have || (eof && (!go_on || !next_set || next_bad))) {
            rc = FEED_END;
            break;
        }
        if (late)
            break;
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int feed_read_error(void)
{
    pthread_mutex_lock(&mu);
    int e = read_err;
    pthread_mutex_unlock(&mu);
    return e;
}

unsigned feed_level(void)
{
    pthread_mutex_lock(&mu);
    unsigned n = (unsigned)(w - r);
    pthread_mutex_unlock(&mu);
    return n;
}
