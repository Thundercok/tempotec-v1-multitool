/* Host test: decode a file, print its format and length, and check that it
 * has sound in it. Usage: test_decode FILE EXPECTED_SECONDS */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "decode.h"

/* test_decode --same A B: both files decode to the same samples, and those
 * are finer than 16 bits. */
static int same(const char *a, const char *b)
{
    dec_t *x, *y;
    if (dec_open(&x, a) != 0 || dec_open(&y, b) != 0)
        return printf("FAIL open\n"), 1;
    static int32_t p[2048], q[2048];
    int32_t low = 0;
    long n, m, total = 0;
    do {
        n = dec_read(x, p, 1024);
        m = dec_read(y, q, 1024);
        if (n != m || (n > 0 && memcmp(p, q, (size_t)n * 2 * sizeof *p) != 0))
            return printf("FAIL differ near frame %ld\n", total), 1;
        for (long i = 0; i < n * 2; i++)
            low |= p[i] & 0xffff;
        total += n;
    } while (n > 0);
    dec_close(x);
    dec_close(y);
    printf("%s: %ld frames, low bits %04x\n", low && total ? "PASS" : "FAIL", total, (unsigned)low);
    return !(low && total);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--same") == 0)
        return same(argv[2], argv[3]);
    if (argc != 3) {
        fprintf(stderr, "usage: %s FILE EXPECTED_SECONDS\n", argv[0]);
        return 2;
    }
    double expected = atof(argv[2]);

    dec_t *d;
    if (dec_open(&d, argv[1]) != 0) {
        fprintf(stderr, "FAIL open %s\n", argv[1]);
        return 1;
    }

    unsigned ch = dec_channels(d);
    unsigned rate = dec_rate(d);
    int32_t buf[1024 * 2];
    unsigned long long frames = 0;
    int peak = 0;
    for (;;) {
        long n = dec_read(d, buf, 1024);
        if (n < 0) {
            fprintf(stderr, "FAIL read error after %llu frames\n", frames);
            dec_close(d);
            return 1;
        }
        if (n == 0)
            break;
        for (long i = 0; i < n * (long)ch; i++) {
            int v = abs(buf[i] >> 16);
            if (v > peak)
                peak = v;
        }
        frames += (unsigned long long)n;
    }
    dec_close(d);

    double seconds = (double)frames / rate;
    printf("rate=%u channels=%u frames=%llu seconds=%.3f peak=%d\n",
           rate, ch, frames, seconds, peak);

    int ok = 1;
    if (rate != 44100 || ch != 2) {
        printf("FAIL format is not 44100 Hz stereo\n");
        ok = 0;
    }
    if (seconds < expected - 0.1 || seconds > expected + 0.1) {
        printf("FAIL length %.3f s, expected %.3f s\n", seconds, expected);
        ok = 0;
    }
    if (peak < 1000) {
        printf("FAIL output is silent (peak %d)\n", peak);
        ok = 0;
    }
    printf(ok ? "PASS\n" : "FAILED\n");
    return ok ? 0 : 1;
}
