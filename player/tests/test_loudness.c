/* Adaptive loudness: bypass when off, bass lift at low volume, ramp. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "loudness.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static float rms(const float *b, unsigned n)
{
    double s = 0;
    for (unsigned i = 0; i < n; i++)
        s += (double)b[i] * b[i];
    return (float)sqrt(s / n);
}

int main(void)
{
    loudness_t l;
    float dry[512], wet[512];
    loudness_init(&l);
    check(!loudness_active(&l), "starts off");

    for (int i = 0; i < 256; i++) {
        float x = 0.25f * sinf(2.0f * 3.14159265f * 80.0f * i / 44100.0f);
        dry[2 * i] = dry[2 * i + 1] = x;
    }
    memcpy(wet, dry, sizeof dry);
    loudness_process(&l, wet, 256);
    check(memcmp(dry, wet, sizeof dry) == 0, "off leaves the samples");

    loudness_set(&l, 2, 44100, 4, 20, 1);
    check(loudness_active(&l), "standard at low volume is active");
    for (int k = 0; k < 40; k++) {
        memcpy(wet, dry, sizeof dry);
        loudness_process(&l, wet, 256);
    }
    check(memcmp(dry, wet, sizeof dry) != 0, "low volume changes the samples");
    check(rms(wet, 512) > 0.01f, "low volume still has a signal");
    check(fabsf(wet[0]) <= 1.5f && fabsf(wet[1]) <= 1.5f, "stays near full scale");

    loudness_set(&l, 0, 44100, 20, 20, 1);
    for (int k = 0; k < 40; k++) {
        memcpy(wet, dry, sizeof dry);
        loudness_process(&l, wet, 256);
    }
    check(!loudness_active(&l), "returns to bypass after the ramp");
    return fails ? 1 : 0;
}
