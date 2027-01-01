#include "rewind.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "pcm.h"

#define BLOCK 4096                     /* frames written at a time */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
/* under mu */
static int16_t *ring;
static size_t cap;                     /* frames it holds */
static unsigned long long total;       /* frames put in since the rate last changed */
static unsigned rate, era;             /* era: counts those changes */
static rw_state_t state;
static char note[96];
static unsigned note_s;

static pthread_t thread;
static unsigned long long from, upto;  /* what a save writes: fixed when it was asked for */
static unsigned at_rate, at_era;
static int to_join;
static char dir[512];

size_t rw_budget(unsigned long long avail)
{
    if (avail < RW_LEAVE_BYTES + (unsigned long long)RW_MIN_BYTES)
        return 0;
    avail -= RW_LEAVE_BYTES;
    return avail > RW_MAX_BYTES ? RW_MAX_BYTES : (size_t)avail;
}

static unsigned long long mem_available(void)
{
    char l[96];
    unsigned long long kb = 64 << 10;      /* not told (a Mac, in tests): enough */
    FILE *f = fopen("/proc/meminfo", "r");
    while (f && fgets(l, sizeof l, f))
        if (sscanf(l, "MemAvailable: %llu", &kb) == 1)
            break;
    if (f)
        fclose(f);
    return kb * 1024;
}

int rw_open(size_t bytes)
{
    if (!bytes)
        bytes = rw_budget(mem_available());
    int16_t *p = bytes >= 4 ? malloc(bytes) : NULL;
    pthread_mutex_lock(&mu);
    free(ring);
    ring = p;
    cap = p ? bytes / 4 : 0;
    total = 0;
    rate = 0;
    era++;
    state = RW_NOTHING;
    pthread_mutex_unlock(&mu);
    return p ? 0 : -1;
}

static void join_it(void)
{
    if (to_join)
        pthread_join(thread, NULL);
    to_join = 0;
}

void rw_close(void)
{
    join_it();
    pthread_mutex_lock(&mu);
    free(ring);
    ring = NULL;
    cap = 0;
    total = 0;
    pthread_mutex_unlock(&mu);
}

/* One pass over the samples does both: the pump runs on a CPU that USB sound
 * keeps busy. The largest of a side is kept as max(v, ~v), which is |v| but for
 * the last bit and never overflows. */
static void take(int16_t *to, const int32_t *b, unsigned frames, int32_t top[2])
{
    int32_t l = top[0], r = top[1];
    for (unsigned i = 0; i < frames; i++, b += 2) {
        int32_t x = b[0], y = b[1];
        if (to) {
            *to++ = pcm_s16(x);
            *to++ = pcm_s16(y);
        }
        x ^= x >> 31;
        y ^= y >> 31;
        l = x > l ? x : l;
        r = y > r ? y : r;
    }
    top[0] = l;
    top[1] = r;
}

void rw_feed(const int32_t *b, unsigned frames, unsigned r, int peak[2])
{
    int32_t top[2] = {0, 0};
    pthread_mutex_lock(&mu);
    if (ring && r) {
        if (r != rate) {
            rate = r;
            total = 0;
            era++;
        }
        size_t at = (size_t)(total % cap);
        total += frames;
        while (frames) {                       /* in two parts where the ring ends */
            unsigned n = frames < cap - at ? frames : (unsigned)(cap - at);
            take(ring + at * 2, b, n, top);
            b += n * 2;
            frames -= n;
            at = 0;
        }
    } else {
        take(NULL, b, frames, top);
    }
    pthread_mutex_unlock(&mu);
    if (peak) {
        peak[0] = (int)(((uint32_t)top[0] + 0xffffu) >> 16);
        peak[1] = (int)(((uint32_t)top[1] + 0xffffu) >> 16);
    }
}

unsigned rw_seconds(void)
{
    pthread_mutex_lock(&mu);
    unsigned long long n = total < cap ? total : cap;
    unsigned s = rate ? (unsigned)(n / rate) : 0;
    pthread_mutex_unlock(&mu);
    return s;
}

static void le(uint8_t *p, unsigned long v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static int header(FILE *f, unsigned r, unsigned long bytes)
{
    uint8_t h[44] = "RIFF....WAVEfmt ";
    le(h + 4, bytes + 36, 4);
    le(h + 16, 16, 4);
    le(h + 20, 1, 2);
    le(h + 22, 2, 2);
    le(h + 24, r, 4);
    le(h + 28, r * 4ul, 4);
    le(h + 32, 4, 2);
    le(h + 34, 16, 2);
    memcpy(h + 36, "data", 4);
    le(h + 40, bytes, 4);
    return fwrite(h, sizeof h, 1, f) == 1 ? 0 : -1;
}

/* From the oldest on. The card is many times faster than the music, so the pump
 * never catches up; if it does, the file would have a jump in it: give up. */
static const char *write_all(FILE *f, unsigned long long at, unsigned long long end, unsigned r, unsigned my)
{
    static int16_t b[BLOCK * 2];
    if (header(f, r, (unsigned long)(end - at) * 4) != 0)
        return "The card is full or read-only";
    while (at < end) {
        size_t n = end - at < BLOCK ? (size_t)(end - at) : BLOCK;
        pthread_mutex_lock(&mu);
        int lost = era != my || total > at + cap;
        for (size_t i = 0; !lost && i < n; i++) {
            size_t k = (size_t)((at + i) % cap);
            b[i * 2] = ring[k * 2];
            b[i * 2 + 1] = ring[k * 2 + 1];
        }
        pthread_mutex_unlock(&mu);
        if (lost)
            return "The card was too slow";
        if (fwrite(b, 4, n, f) != n)
            return "The card is full or read-only";
        at += n;
    }
    return NULL;
}

static void *save(void *arg)
{
    (void)arg;
    char name[64], path[640], tmp[640], t[32];
    const unsigned long long at = from, end = upto;
    const unsigned r = at_rate, my = at_era;
    const char *bad = NULL;
    struct statvfs v;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(t, sizeof t, "%Y-%m-%d %H.%M.%S", &tm);
    snprintf(name, sizeof name, "Mac %s.wav", t);
    if (mkdir(dir, 0755) != 0 && errno != EEXIST)
        bad = "The card is full or read-only";
    else if (statvfs(dir, &v) == 0 && (unsigned long long)v.f_bavail * v.f_frsize < (end - at) * 4 + (1u << 20))
        bad = "The card is full";
    snprintf(path, sizeof path, "%s/%s", dir, name);
    for (int i = 2; !bad && access(path, F_OK) == 0 && i < 100; i++) {
        snprintf(name, sizeof name, "Mac %s (%d).wav", t, i);
        snprintf(path, sizeof path, "%s/%s", dir, name);
    }
    snprintf(tmp, sizeof tmp, "%s/.saving", dir);
    FILE *f = bad ? NULL : fopen(tmp, "wb");
    if (!bad && !f)
        bad = "The card is full or read-only";
    if (f) {
        bad = write_all(f, at, end, r, my);
        if ((fflush(f) != 0 || fsync(fileno(f)) != 0) && !bad)
            bad = "The card is full or read-only";
        if (fclose(f) != 0 && !bad)
            bad = "The card is full or read-only";
        if (!bad && rename(tmp, path) != 0)
            bad = "The card is full or read-only";
        if (bad)
            unlink(tmp);
    }
    pthread_mutex_lock(&mu);
    state = bad ? RW_FAILED : RW_SAVED;
    note_s = r ? (unsigned)((end - at) / r) : 0;
    snprintf(note, sizeof note, "%s", bad ? bad : name);
    pthread_mutex_unlock(&mu);
    return NULL;
}

int rw_save(const char *folder)
{
    pthread_mutex_lock(&mu);
    int ok = ring && total && rate && state != RW_SAVING;
    if (ok) {
        state = RW_SAVING;
        upto = total;
        from = total > cap ? total - cap + (cap > rate ? rate / 2 : 0) : 0;      /* a head start on the pump */
        at_rate = rate;
        at_era = era;
    }
    pthread_mutex_unlock(&mu);
    if (!ok)
        return -1;
    join_it();
    snprintf(dir, sizeof dir, "%s", folder);
    if (pthread_create(&thread, NULL, save, NULL) != 0) {
        pthread_mutex_lock(&mu);
        state = RW_NOTHING;
        pthread_mutex_unlock(&mu);
        return -1;
    }
    to_join = 1;
    return 0;
}

rw_state_t rw_poll(char *msg, size_t n, unsigned *seconds)
{
    pthread_mutex_lock(&mu);
    rw_state_t s = state;
    if (msg && n)
        snprintf(msg, n, "%s", s == RW_SAVED || s == RW_FAILED ? note : "");
    if (seconds)
        *seconds = note_s;
    if (s == RW_SAVED || s == RW_FAILED)
        state = RW_NOTHING;
    pthread_mutex_unlock(&mu);
    return s;
}
