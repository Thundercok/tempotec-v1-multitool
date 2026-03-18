/* Host test: decode a file, print its format and length, and check that it
 * has sound in it. Usage: test_decode FILE EXPECTED_SECONDS */
#include <stdio.h>
#include <stdlib.h>

#include "decode.h"

int main(int argc, char **argv)
{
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
    int16_t buf[1024 * 2];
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
            int v = buf[i] < 0 ? -buf[i] : buf[i];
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
