/* Rewind: what is kept, what is dropped, and that the file on the card is exactly
 * the last minutes of the sound, while more of it comes in. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/pcm.h"
#include "../src/rewind.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static unsigned count;                 /* every frame has its own value, so a gap shows */
static void feed(unsigned frames, unsigned rate)
{
    static int32_t b[1024 * 2];
    while (frames) {
        unsigned n = frames < 1024 ? frames : 1024;
        for (unsigned i = 0; i < n; i++, count++) {
            b[i * 2] = (int32_t)((count % 30000u) << 16);
            b[i * 2 + 1] = -(int32_t)((count % 30000u) << 16);
        }
        rw_feed(b, n, rate, NULL);
        frames -= n;
    }
}

static rw_state_t wait_for_it(char *msg, size_t n, unsigned *s)
{
    for (int i = 0; i < 1000; i++) {
        rw_state_t st = rw_poll(msg, n, s);
        if (st != RW_SAVING)
            return st;
        usleep(5000);
    }
    return RW_SAVING;
}

static unsigned u32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

int main(void)
{
    char top[] = "/tmp/rewindXXXXXX", dir[64], path[256], msg[96];
    unsigned s = 0;
    if (!mkdtemp(top))
        return 1;
    snprintf(dir, sizeof dir, "%s/Rewind", top);

    OK(rw_budget(10u << 20) == 0, "little memory: none taken");
    OK(rw_budget(30u << 20) == (16u << 20), "14 MB are left alone");
    OK(rw_budget(500u << 20) == RW_MAX_BYTES, "never more than its share");

    {   /* the short sums against the plain ones, at every edge and all over */
        static const int32_t edge[] = {0, 1, -1, 127, 128, 129, -127, -128, -129, 32767, 32768, 32769, -32767, -32768,
                                       -32769, 65535, 65536, -65536, 0x7fffff7f, 0x7fffff80, 0x7fff7fff, 0x7fff8000,
                                       INT32_MAX, INT32_MIN, INT32_MIN + 1};
        int same = 1;
        uint32_t x = 1;
        for (unsigned i = 0; i < 4000000; i++) {
            int32_t v = i < sizeof edge / sizeof edge[0] ? edge[i] : (int32_t)(x = x * 1664525u + 1013904223u);
            int64_t a = ((int64_t)v + 32768) >> 16, b = ((int64_t)v + 128) >> 8;
            same &= pcm_s16(v) == (a > 32767 ? 32767 : a) && pcm_s24(v) == (b > 8388607 ? 8388607 : b);
        }
        OK(same, "16 and 24 bits are rounded as with 64-bit sums");
        int pk[2];
        int32_t b[6] = {1 << 28, -(1 << 26), 5, INT32_MIN, -7, 9};
        rw_feed(b, 1, 44100, pk);
        OK(pk[0] == 1 << 12 && pk[1] == 1 << 10, "each side's peak, with no memory for the sound");
        rw_feed(b, 3, 44100, pk);
        OK(pk[0] == 1 << 12 && pk[1] == 32768, "full scale is 32768, on the minus side too");
        rw_feed(b + 4, 1, 44100, pk);
        OK(pk[0] <= 1 && pk[1] == 1, "the faintest sound is not silence");
        memset(b, 0, sizeof b);
        rw_feed(b, 3, 44100, pk);
        OK(!pk[0] && !pk[1], "zeros are");
    }
    OK(rw_seconds() == 0 && rw_save(dir) != 0, "closed: nothing to save");
    OK(rw_open(8000 * 4 * 10) == 0, "10 s at 8 kHz");
    OK(rw_save(dir) != 0, "empty: nothing to save");
    feed(8000 * 3, 8000);
    OK(rw_seconds() == 3, "3 s in, 3 s kept");
    feed(8000 * 30, 8000);
    OK(rw_seconds() == 10, "more than it holds: the last 10 s");

    OK(rw_save(dir) == 0 && rw_save(dir) != 0, "one save at a time");
    for (int i = 0; i < 20; i++) {     /* the sound goes on */
        feed(80, 8000);
        usleep(1000);
    }
    OK(wait_for_it(msg, sizeof msg, &s) == RW_SAVED && s == 9, "saved, all but the head start");
    OK(rw_poll(msg, sizeof msg, NULL) == RW_NOTHING, "told once");
    DIR *d = opendir(dir);
    int files = 0;
    for (struct dirent *e; d && (e = readdir(d));)
        if (e->d_name[0] != '.')
            files++, snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
    if (d)
        closedir(d);
    OK(files == 1 && strncmp(strrchr(path, '/'), "/Mac 20", 7) == 0, "one file, named by the time");
    snprintf(msg, sizeof msg, "%s/.saving", dir);
    OK(access(msg, F_OK) != 0, "and nothing half-written beside it");

    static unsigned char w[8000 * 4 * 10 + 44];
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(w, 1, sizeof w, f) : 0;
    if (f)
        fclose(f);
    unsigned frames = (unsigned)(n - 44) / 4;
    OK(memcmp(w, "RIFF", 4) == 0 && u32(w + 24) == 8000 && u32(w + 40) == n - 44 && frames == 8000 * 10 - 4000, "a right WAV");
    int whole = 1;
    for (unsigned i = 1; i < frames; i++) {
        int a = (short)(w[44 + i * 4 - 4] | w[45 + i * 4 - 4] << 8), b = (short)(w[44 + i * 4] | w[45 + i * 4] << 8);
        whole &= b == (a + 1) % 30000;
    }
    int last = (short)(w[n - 4] | w[n - 3] << 8);
    OK(whole, "without a gap or a jump");
    OK(last == (int)((8000u * 33 - 1) % 30000), "up to the moment of the press");

    OK(rw_save(dir) == 0 && wait_for_it(msg, sizeof msg, &s) == RW_SAVED, "again, in the same second");
    feed(100, 48000);
    OK(rw_seconds() == 0, "another rate starts afresh");
    feed(48000, 48000);
    OK(rw_save("/dev/null/no") == 0 && wait_for_it(msg, sizeof msg, &s) == RW_FAILED && strstr(msg, "card"), "no card: says so");
    rw_close();
    OK(rw_seconds() == 0, "closed");

    char cmd[80];
    snprintf(cmd, sizeof cmd, "rm -rf %s", top);
    if (system(cmd) != 0)
        fail++;
    printf("rewind: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
