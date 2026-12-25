#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "tagwatch.h"

static int pass, fail;
#define OK(c, m) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", m, __LINE__); } } while (0)

int audio_open(unsigned r, unsigned c) { (void)r; (void)c; return 0; }
int audio_write(const int16_t *b, unsigned f) { (void)b; (void)f; return 0; }
void audio_close(void) {}

#define MIN 60000L
static tagwatch_t w;
static blescan_t b;
static long t;

static ble_dev_t *put(int id, int kind, int away, int random)
{
    ble_dev_t *d = &b.d[b.n++];
    memset(d, 0, sizeof *d);
    d->addr[0] = (uint8_t)id;
    d->addr[5] = random ? 0x40 : 0x02;
    d->random = (uint8_t)random;
    d->kind = (uint8_t)kind;
    d->away = (uint8_t)away;
    d->level = -60 * 16;
    return d;
}

/* n checks, 2 min apart, at `place` (its things: 10 * place + 0..4), with a
 * tag heard or not. Returns the alerts. */
static int stay(int place, int things, int tag, int n)
{
    int a = 0;
    for (int k = 0; k < n; k++) {
        blescan_init(&b);
        for (int i = 0; i < things; i++)
            put(10 * place + i, BLE_TV, 0, 0);
        put(200 + (int)(t / MIN) % 50, BLE_APPLE, 0, 1);     /* phones come and go */
        if (tag)
            put(tag, BLE_TAG, 1, 1);
        a += tagwatch_check(&w, &b, t);
        t += 2 * MIN;
    }
    return a;
}

static void fresh(void) { tagwatch_init(&w); t = 1000; }

int main(void)
{
    fresh();
    OK(stay(1, 5, 99, 300) == 0 && w.n == 1 && w.t[0].places == 1, "a tag next door, 10 hours: no alert");
    OK(stay(2, 5, 0, 60) == 0 && stay(1, 5, 99, 60) == 0, "out and home again without it: no alert");

    fresh();
    stay(1, 5, 99, 10);
    OK(w.place == 0 && stay(2, 5, 99, 1) == 0 && w.place == 0, "one check elsewhere is not a journey");
    OK(stay(2, 5, 99, 1) == 1 && w.place == 1 && w.t[0].alert && tagwatch_alerts(&w) == 1, "it came along: alert");
    OK(stay(2, 5, 99, 20) == 0 && stay(3, 5, 99, 5) == 0, "told once");
    tagwatch_mine(&w, 0, 1, t);
    OK(!tagwatch_alerts(&w) && stay(4, 5, 99, 10) == 0 && stay(5, 5, 99, 10) == 0, "mine: quiet");
    tagwatch_mine(&w, 0, 0, t);
    OK(stay(5, 5, 99, 6) == 0 && stay(6, 5, 99, 6) == 1, "not mine after all: starts over");

    fresh();
    stay(1, 5, 0, 5);
    OK(stay(2, 5, 99, 20) == 0, "a tag met at the new place: no alert");
    fresh();
    stay(1, 5, 99, 5);
    OK(stay(0, 0, 99, 5) == 1, "out into the open, where nothing else is heard");
    fresh();
    OK(stay(1, 2, 99, 10) == 0 && stay(2, 5, 99, 10) == 0 && w.place == 0, "two things do not make a place");
    fresh();
    stay(1, 5, 99, 2);
    int early = stay(2, 5, 99, 2);
    OK(!early && w.t[0].places == 2 && stay(2, 5, 99, 3) == 1, "less than ten minutes: waits");

    /* the way there: it is not heard in every check */
    fresh();
    stay(1, 5, 99, 6);
    stay(2, 5, 0, TW_MISSED);
    OK(stay(2, 5, 99, 1) == 1, "missed three times: still the same journey");
    fresh();
    stay(1, 5, 99, 6);
    stay(2, 5, 0, TW_MISSED + 1);
    OK(stay(2, 5, 99, 20) == 0, "missed more often: it was left behind");

    /* own things that travel along do not hide the journey */
    fresh();
    int a = 0;
    for (int k = 0; k < 16; k++) {
        blescan_init(&b);
        for (int i = 0; i < 5; i++)
            put((k < 8 ? 10 : 20) + i, BLE_TV, 0, 0);
        put(77, BLE_AUDIO, 0, 0);
        put(99, BLE_GOOGLE, 1, 1);
        put(98, BLE_FINDMY, 0, 1);
        put(97, BLE_SMARTTAG, 0, 1);
        a += tagwatch_check(&w, &b, t += 2 * MIN);
    }
    OK(a == 1 && w.n == 1, "own earbuds come along; tags with their owner are left out");

    /* full tables */
    fresh();
    for (int k = 0; k < 40; k++) {
        blescan_init(&b);
        for (int i = 0; i < BLE_MAX; i++)
            put((k * 7 + i) % 250, i % 2 ? BLE_TILE : BLE_TV, i % 2, 0);
        tagwatch_check(&w, &b, t += 2 * MIN);
    }
    OK(w.n <= TW_TAGS && w.nfix <= TW_FIXED, "crowds do not overflow it");
    stay(1, 5, 0, 1);
    t += 26 * 60 * MIN;
    stay(1, 5, 0, 1);
    OK(w.n == 0, "forgotten after a day");
    tagwatch_mine(&w, 3, 1, t);
    tagwatch_mine(&w, -1, 1, t);

    printf("%d passed, %d failed\n", pass, fail);
    return fail != 0;
}
