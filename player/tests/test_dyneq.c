/* Dynamic EQ: bypass when off, cuts a loud bass tone, fades out. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dyneq.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static float peak(const float *b, unsigned n)
{
    float p = 0;
    for (unsigned i = 0; i < n; i++)
        if (fabsf(b[i]) > p)
            p = fabsf(b[i]);
    return p;
}

int main(void)
{
    dyneq_t d;
    float dry[512], wet[512];
    dyneq_init(&d);
    check(!dyneq_active(&d), "starts off");

    for (int i = 0; i < 256; i++) {
        float x = 0.8f * sinf(2.0f * 3.14159265f * 85.0f * i / 44100.0f);
        dry[2 * i] = dry[2 * i + 1] = x;
    }
    memcpy(wet, dry, sizeof dry);
    dyneq_process(&d, wet, 256);
    check(memcmp(dry, wet, sizeof dry) == 0, "off leaves the samples");

    dyneq_set(&d, 2, 44100);
    check(dyneq_active(&d), "medium is active");
    memcpy(wet, dry, sizeof dry);
    for (int k = 0; k < 80; k++) {
        memcpy(wet, dry, sizeof dry);
        dyneq_process(&d, wet, 256);
    }
    check(peak(wet, 512) < peak(dry, 512), "a loud 85 Hz tone is reduced");
    check(peak(wet, 512) > 0.2f, "the cut stays bounded");

    dyneq_set(&d, 0, 44100);
    for (int k = 0; k < 80; k++) {
        memcpy(wet, dry, sizeof dry);
        dyneq_process(&d, wet, 256);
    }
    check(!dyneq_active(&d), "returns to bypass after the fade");
    return fails ? 1 : 0;
}
