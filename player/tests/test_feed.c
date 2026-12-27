/* Decode-ahead buffer: every frame of the test files carries its track and
 * number, so a lost, repeated or foreign frame shows. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "decode.h"
#include "feed.h"
#include "pcm.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static char dir[] = "/tmp/feedXXXXXX";
static char path[5][64];
static const unsigned len[4] = {30000, 20000, 25000, 400000};   /* 3: longer than the ring */

static void put32(FILE *f, unsigned v) { for (int i = 0; i < 4; i++) fputc(v >> (8 * i) & 255, f); }

/* 24-bit stereo WAV: left = the frame's number, right = the track's. */
static void make(int k)
{
    snprintf(path[k], sizeof path[k], "%s/%d.wav", dir, k);
    FILE *f = fopen(path[k], "wb");
    fwrite("RIFF", 1, 4, f); put32(f, 36 + len[k] * 6); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put32(f, 1 | 2 << 16); put32(f, 44100); put32(f, 44100 * 6); put32(f, 6 | 24 << 16);
    fwrite("data", 1, 4, f); put32(f, len[k] * 6);
    for (unsigned i = 0; i < len[k]; i++)
        for (unsigned v = i, c = 0; c < 2; c++, v = (unsigned)k + 1)
            for (int b = 0; b < 3; b++)
                fputc(v >> (8 * b) & 255, f);
    fclose(f);
}

static void ms(int n) { struct timespec t = {0, n * 1000000L}; nanosleep(&t, NULL); }

/* Reads until something else than frames of track k from `at` comes: returns
 * that (FEED_NEXT, FEED_END), or 99 at a wrong frame. *at is moved on. */
static int play(int k, unsigned *at, unsigned stop, int go_on)
{
    static int32_t b[2048];
    feed_track_t t;
    while (*at < stop) {
        int n = feed_read(b, 1 + (unsigned)rand() % 1024, go_on, &t);
        if (n < 0)
            return n;
        for (int i = 0; i < n; i++, ++*at)
            if (b[i * 2] >> 8 != (int)*at || b[i * 2 + 1] >> 8 != k + 1)
                return 99;
    }
    return 0;
}

int main(void)
{
    if (!mkdtemp(dir))
        return 1;
    for (int k = 0; k < 4; k++)
        make(k);
    snprintf(path[4], sizeof path[4], "%s/missing.wav", dir);
    feed_track_t t;
    unsigned at = 0;
    check(feed_start() == 0, "start");
    check(feed_open(path[4], 0, &t) == -1, "a missing file does not open");
    check(play(0, &at, 1, 1) == FEED_END, "and nothing comes out");

    check(feed_open(path[3], 0, &t) == 0 && t.rate == 44100 && t.length == len[3], "open");
    ms(100);
    check(feed_level() > FEED_FRAMES - 1024 && feed_level() <= FEED_FRAMES, "fills up and stops at the size");
    at = 0;
    check(play(3, &at, ~0u, 1) == FEED_END && at == len[3], "a track longer than the buffer, every frame");

    at = 0;
    feed_open(path[0], 0, &t);
    feed_set_next(path[1]);
    check(play(0, &at, ~0u, 1) == FEED_NEXT && at == len[0], "next track right after the last frame");
    at = 0;
    check(play(1, &at, ~0u, 1) == FEED_END && at == len[1], "it plays whole, once, then the end");

    at = 0;
    feed_open(path[0], 0, &t);
    feed_set_next(path[1]);
    ms(60);
    check(feed_level() == len[0] + len[1], "next track is decoded ahead");
    play(0, &at, 5000, 1);
    feed_set_next(path[2]);
    check(play(0, &at, ~0u, 1) == FEED_NEXT && at == len[0], "another next: this track is untouched");
    at = 0;
    check(play(2, &at, ~0u, 1) == FEED_END && at == len[2], "and the new one follows");

    feed_open(path[0], 0, &t);
    feed_set_next(path[1]);
    ms(60);
    at = (unsigned)feed_seek(1000);
    check(at == 1000 && play(0, &at, 9000, 1) == 0, "seek stays in this track with the next one ahead");
    ms(60);
    feed_set_next(NULL);
    at = (unsigned)feed_seek(700);
    check(at == 700 && play(0, &at, ~0u, 1) == FEED_END && at == len[0], "seek after the next was taken back");

    feed_open(path[0], 0, &t);
    feed_set_next(path[4]);
    at = 0;
    check(play(0, &at, ~0u, 1) == FEED_END && at == len[0], "next cannot be opened: the end");
    feed_set_next(path[1]);
    at = 0;
    check(play(0, &at, 1, 1) == FEED_NEXT, "a late next is still taken");

    feed_open(path[0], 0, &t);
    feed_set_next(path[0]);
    ms(60);
    at = 0;
    check(play(0, &at, ~0u, 0) == FEED_END && at == len[0], "fading out: the next track is held back");
    check(play(0, &at, ~0u, 1) == FEED_NEXT, "and starts on resume (repeat one)");

    check(feed_open(path[0], 500, &t) == 0 && t.start == 22050, "open in the middle");
    at = 22050;
    check(play(0, &at, 23000, 1) == 0, "plays from there");
    feed_close();
    check(play(0, &at, 24000, 1) == FEED_END, "closed: nothing left");

    /* Any order of keys. */
    srand(1);
    int bad = 0, cur = 0, next = -1;
    at = 0;
    feed_open(path[0], 0, &t);
    feed_set_next(NULL);
    for (int i = 0; i < 3000 && !bad; i++) {
        int op = rand() % 10;
        if (op < 3) {
            next = rand() % 4 - 1;
            feed_set_next(next < 0 ? NULL : path[next]);
        } else if (op == 3) {
            at = (unsigned)rand() % len[cur];
            bad = feed_seek(at) != (long long)at;
        } else {
            int rc = play(cur, &at, at + (unsigned)rand() % 9000, 1);
            if (rc == FEED_NEXT) {
                bad = next < 0 || at != len[cur];
                cur = next;
                next = -1;
                at = 0;
            } else if (rc == FEED_END) {
                bad = next >= 0 || at != len[cur];
                cur = rand() % 3;
                at = 0;
                bad |= feed_open(path[cur], 0, &t) != 0;
            } else {
                bad = rc != 0;
            }
        }
    }
    check(!bad, "3000 random seeks, next changes and reads: never a wrong frame");
    feed_stop();

    /* 16-bit output. */
    int32_t in[4096];
    int16_t o[4096];
    uint32_t seed = 1;
    int same = 1;
    for (int i = 0; i < 4096; i++)
        in[i] = (i * 16 - 32768) * 65536;
    pcm_to_s16(o, in, 4096, &seed);
    for (int i = 0; i < 4096; i++)
        same &= o[i] == i * 16 - 32768 && pcm_s24(in[i]) == o[i] * 256;
    check(same, "16-bit music reaches the DAC bit for bit, as 16 or 24-bit");
    long sum = 0;
    for (int i = 0; i < 4096; i++)
        in[i] = 100 * 65536 + 16384;                 /* a quarter step above 100 */
    pcm_to_s16(o, in, 4096, &seed);
    for (int i = 0; i < 4096; i++)
        sum += o[i] - 100;
    check(sum > 4096 / 5 && sum < 4096 * 3 / 10, "dither keeps a quarter step on average");
    in[0] = INT32_MAX;
    in[1] = INT32_MIN + 1;
    pcm_to_s16(o, in, 2, &seed);
    check(o[0] >= 32766 && o[1] <= -32767 && pcm_s24(INT32_MAX) == 8388607 && pcm_s16(INT32_MAX) == 32767,
          "full scale does not wrap");

    for (int k = 0; k < 4; k++)
        remove(path[k]);
    /* Only regular files are music: a FIFO (a CUE FILE line can name the
     * player's own /tmp/v1ctl) would block the reader for ever. */
    {
        char fifo[96], sub[96];
        snprintf(fifo, sizeof fifo, "%s/fifo.wav", dir);
        snprintf(sub, sizeof sub, "%s/folder.flac", dir);
        mkfifo(fifo, 0600);
        mkdir(sub, 0700);
        dec_t *dd = NULL;
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        int rc = dec_open(&dd, fifo);
        clock_gettime(CLOCK_MONOTONIC, &b);
        check(rc != 0 && !dd && b.tv_sec - a.tv_sec < 2, "a FIFO is refused at once, not waited on");
        check(dec_open(&dd, sub) != 0 && !dd, "a folder is refused");
        unlink(fifo);
        rmdir(sub);
    }
    rmdir(dir);
    return fails != 0;
}
