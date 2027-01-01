#include "feed.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "decode.h"
#include "library.h"
#include "tags.h"

#define CHUNK 1024                         /* frames decoded at a time */
#define MAX_FEED_FRAMES (768000u)          /* four seconds at 192 kHz with crossfade */
#define WAIT_MS 100

enum { RQ_NONE, RQ_OPEN, RQ_SEEK, RQ_CLOSE, RQ_QUIT };

static pthread_t thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t to_reader = PTHREAD_COND_INITIALIZER;   /* room, or a request */
static pthread_cond_t to_engine = PTHREAD_COND_INITIALIZER;   /* data, or it is done */

/* All below is guarded by mu, except `ring` between w and w + room and `dec`,
 * which only the reader thread touches. */
static int32_t *ring;
static unsigned ring_frames = FEED_FRAMES;
static unsigned rate_hint;
static unsigned playing_rate;             /* rate of the track being read */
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

/* The old tail stays in the ring until the next track is accepted. The
 * decoded prefix is used for the overlap and then queued as ordinary PCM. */
static int crossfade_ms;
static int32_t *mix;
static unsigned mix_n, mix_written, mix_overlap;
static unsigned long long mix_at, mix_end;
static int mix_eof, mix_error;
static char cur_album[TAG_MAX], join_album[TAG_MAX];

static dec_t *dec;
static int32_t tmp[CHUNK * 2];

static void describe(dec_t *d, const char *path, feed_track_t *t, char album[TAG_MAX])
{
    tags_t g;
    memset(t, 0, sizeof *t);
    album[0] = '\0';
    t->rate = dec_rate(d);
    t->length = dec_length_frames(d);
    if (tags_read(path, &g) >= 0) {
        t->gain_track = g.rg_track;
        t->gain_album = g.rg_album;
        t->has_track = g.has_rg_track;
        t->has_album = g.has_rg_album;
        snprintf(album, TAG_MAX, "%s", g.album);
    }
}

static void drop_dec(void)
{
    if (dec)
        dec_close(dec);
    dec = NULL;
}

/* Decodes into tmp as stereo: mono on both sides, the front pair of more. */
static long decode_from(dec_t *d, int32_t *out, unsigned limit)
{
    unsigned ch = dec_channels(d);
    if (!ch)
        return -1;
    unsigned max = ch > 2 ? CHUNK * 2 / ch : CHUNK;
    if (limit < max)
        max = limit;
    long n = dec_read(d, out, max);
    if (ch == 1) {
        for (long i = n - 1; i >= 0; i--)
            out[i * 2] = out[i * 2 + 1] = out[i];
    } else if (ch > 2) {
        for (long i = 0; i < n; i++) {
            out[i * 2] = out[(unsigned long)i * ch];
            out[i * 2 + 1] = out[(unsigned long)i * ch + 1];
        }
    }
    return n;
}

static unsigned refill_at(void) { return ring_frames / 4 * 3; }

/* Ring positions are absolute. Copy only unread frames when changing its
 * size, keeping transition markers valid. The caller holds mu. */
static void size_ring(unsigned rate)
{
    if (!ring || !rate)
        return;
    unsigned long long want = (unsigned long long)rate * 2;
    if (crossfade_ms > 1000) {
        unsigned long long fade = (unsigned long long)rate * (crossfade_ms + 1000) / 1000;
        if (fade > want)
            want = fade;
    }
    unsigned frames = want > MAX_FEED_FRAMES ? MAX_FEED_FRAMES : (unsigned)want;
    frames = (frames + CHUNK - 1) / CHUNK * CHUNK;
    if (frames < FEED_FRAMES)
        frames = FEED_FRAMES;
    unsigned used = (unsigned)(w - r);
    if (frames == ring_frames || used > frames)
        return;
    int32_t *p = malloc((size_t)frames * 2 * sizeof *p);
    if (!p)
        return;
    for (unsigned i = 0; i < used;) {
        unsigned src = (unsigned)((r + i) % ring_frames);
        unsigned dst = (unsigned)((r + i) % frames);
        unsigned n = used - i;
        if (n > ring_frames - src)
            n = ring_frames - src;
        if (n > frames - dst)
            n = frames - dst;
        memcpy(p + (size_t)dst * 2, ring + (size_t)src * 2, (size_t)n * 2 * sizeof *p);
        i += n;
    }
    free(ring);
    ring = p;
    ring_frames = frames;
}

static void clear_mix(void)
{
    free(mix);
    mix = NULL;
    mix_n = mix_written = mix_overlap = 0;
    mix_at = mix_end = 0;
    mix_eof = mix_error = 0;
}

/* Only blend across folders; keeping a folder together preserves album gaps.
 * A missing folder separator is treated as the same folder. */
static int different_folder(const char *a, const char *b)
{
    const char *sa = strrchr(a, '/'), *sb = strrchr(b, '/');
    size_t na = sa ? (size_t)(sa - a) : 0, nb = sb ? (size_t)(sb - b) : 0;
    return na != nb || (na && memcmp(a, b, na) != 0);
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
        describe(dec, path, &t, cur_album);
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
    if (what != RQ_SEEK || reopen || req_result >= 0) {
        clear_mix();
        empty_ring();
    }
    if (what == RQ_OPEN && ok && t.rate) {
        rate_hint = playing_rate = t.rate;
        size_ring(rate_hint);
    }
    if (what == RQ_CLOSE || (what == RQ_OPEN && !ok))
        playing_rate = 0;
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
    char album[TAG_MAX] = "";
    feed_track_t t;
    dec_t *old = dec;
    dec_t *next = NULL;
    unsigned want = 0, n = 0;
    int requested_fade = crossfade_ms;
    int at_end = 0, error = 0;
    int32_t *prefix = NULL;
    memcpy(path, next_path, sizeof path);
    unsigned from_rate = playing_rate;
    if (crossfade_ms && !mix && old && from_rate && different_folder(cur_path, path)) {
        unsigned long long frames = (unsigned long long)from_rate * crossfade_ms / 1000;
        unsigned available = (unsigned)(w - r);
        want = frames < available ? (unsigned)frames : available;
    }
    pthread_mutex_unlock(&mu);
    int ok = dec_open(&next, path) == 0;
    if (ok) {
        describe(next, path, &t, album);
        if (cur_album[0] && album[0] && strcasecmp(cur_album, album) == 0)
            want = 0;                      /* an album can span folders */
        if (want && t.rate == from_rate) {
            prefix = malloc((size_t)want * 2 * sizeof *prefix);
            while (prefix && n < want) {
                unsigned limit = want - n < CHUNK ? want - n : CHUNK;
                long got = decode_from(next, tmp, limit);
                if (got <= 0) {
                    at_end = 1;
                    error = got < 0 && dec_read_error(next);
                    break;
                }
                memcpy(prefix + (size_t)n * 2, tmp, (size_t)got * 2 * sizeof *tmp);
                n += (unsigned)got;
            }
        }
    }
    pthread_mutex_lock(&mu);
    int still = next_set && strcmp(next_path, path) == 0 && requested_fade == crossfade_ms;
    if (ok && still && req == RQ_NONE) {
        dec = next;
        joined = ahead = 1;
        join_at = w;
        join_track = t;
        snprintf(join_album, sizeof join_album, "%s", album);
        eof = 0;
        read_err = 0;
        if (n) {
            /* Playback may have consumed some of the tail while the next
             * file opened. Any extra prefix goes into the ring afterward. */
            unsigned available = (unsigned)(w - r);
            mix_overlap = n < available ? n : available;
            mix_at = join_at = w - mix_overlap;
            mix_end = w;
            mix = prefix;
            mix_n = n;
            mix_written = mix_overlap;
            mix_eof = at_end;
            mix_error = error;
            prefix = NULL;
        } else if (at_end) {
            eof = 1;
            read_err = error;
        }
        rate_hint = t.rate;
        size_ring(rate_hint);
        pthread_mutex_unlock(&mu);
        if (old)
            dec_close(old);
        pthread_mutex_lock(&mu);
    } else {
        if (!ok && still)
            next_bad = 1;
        pthread_mutex_unlock(&mu);
        if (next)
            dec_close(next);
        pthread_mutex_lock(&mu);
    }
    free(prefix);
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
        if (mix && !joined && r >= mix_end && mix_written == mix_n)
            clear_mix();
        if (mix && mix_written < mix_n) {
            unsigned room = ring_frames - (unsigned)(w - r);
            if (!room) {
                pthread_cond_wait(&to_reader, &mu);
                continue;
            }
            unsigned n = mix_n - mix_written;
            if (n > room)
                n = room;
            unsigned at = (unsigned)(w % ring_frames);
            unsigned a = ring_frames - at < n ? ring_frames - at : n;
            memcpy(ring + (size_t)at * 2, mix + (size_t)mix_written * 2, (size_t)a * 2 * sizeof *ring);
            memcpy(ring, mix + (size_t)(mix_written + a) * 2, (size_t)(n - a) * 2 * sizeof *ring);
            mix_written += n;
            w += n;
            if (mix_written == mix_n && mix_eof) {
                eof = 1;
                read_err = mix_error;
            }
            pthread_cond_broadcast(&to_engine);
            continue;
        }
        if (have && eof && !joined && next_set && !next_bad) {
            join_next();
            continue;
        }
        unsigned used = (unsigned)(w - r);
        if (ring_frames - used < CHUNK)
            filling = 0;
        else if (used <= refill_at())
            filling = 1;
        if (!have || eof || !filling) {
            pthread_cond_wait(&to_reader, &mu);
            continue;
        }
        pthread_mutex_unlock(&mu);
        long n = decode_from(dec, tmp, CHUNK);
        pthread_mutex_lock(&mu);
        if (eof)
            continue;                      /* feed_set_next cut this track off */
        if (n <= 0) {
            eof = 1;
            read_err = n < 0 && dec_read_error(dec);
        } else {
            unsigned at = (unsigned)(w % ring_frames);
            unsigned a = ring_frames - at < (unsigned)n ? ring_frames - at : (unsigned)n;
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
        ring = malloc((size_t)ring_frames * 2 * sizeof *ring);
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
    ring_frames = FEED_FRAMES;
    rate_hint = playing_rate = 0;
    cur_album[0] = join_album[0] = '\0';
    clear_mix();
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
        if (mix && join_at == mix_at) {
            w = mix_end;                   /* the original tail is still in the ring */
            clear_mix();
        } else {
            w = join_at;
        }
        joined = 0;
        /* The decoder still points into the discarded next track. A seek
         * must reopen the current path. */
        eof = 1;
    }
    pthread_cond_signal(&to_reader);
    pthread_cond_broadcast(&to_engine);
    pthread_mutex_unlock(&mu);
}

void feed_set_crossfade(int ms)
{
    if (ms < 0 || ms > 3000)
        ms = 0;
    pthread_mutex_lock(&mu);
    if (crossfade_ms != ms && joined) {
        if (mix && join_at == mix_at) {
            w = mix_end;
            clear_mix();
        } else {
            w = join_at;
        }
        /* The next decoder will be opened again using the new setting. */
        joined = 0;
        eof = 1;
        pthread_cond_signal(&to_reader);
    }
    crossfade_ms = ms;
    size_ring(rate_hint);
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
            if (mix && r >= mix_at && r < mix_end && mix_end - r < n)
                n = (unsigned)(mix_end - r);
            unsigned at = (unsigned)(r % ring_frames);
            unsigned a = ring_frames - at < n ? ring_frames - at : n;
            memcpy(buf, ring + (size_t)at * 2, (size_t)a * 2 * sizeof *buf);
            memcpy(buf + (size_t)a * 2, ring, (size_t)(n - a) * 2 * sizeof *buf);
            if (mix && (!joined || join_at != mix_at) && r >= mix_at && r < mix_end && mix_overlap) {
                unsigned offset = (unsigned)(r - mix_at);
                uint32_t k = (uint32_t)(((uint64_t)offset << 24) / mix_overlap);
                uint32_t step = (1u << 24) / mix_overlap;
                for (unsigned i = 0; i < n; i++, k += step) {
                    for (int c = 0; c < 2; c++) {
                        int64_t old = buf[i * 2 + c];
                        int64_t newer = mix[(size_t)(offset + i) * 2 + c];
                        buf[i * 2 + c] = (int32_t)((old * ((1u << 24) - k) + newer * k) >> 24);
                    }
                }
            }
            r += n;
            if ((!filling && w - r <= refill_at()) ||
                (mix && r >= mix_end) || (mix && mix_written < mix_n))
                pthread_cond_signal(&to_reader);
            rc = (int)n;
            break;
        }
        if (joined && go_on) {
            joined = ahead = 0;
            next_set = 0;                  /* used up: the UI names the one after */
            memcpy(cur_path, next_path, sizeof cur_path);
            snprintf(cur_album, sizeof cur_album, "%s", join_album);
            playing_rate = join_track.rate;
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
