/* Wi-Fi by ear (src/air.c): packets made by hand. */
#include <stdio.h>
#include <string.h>

#include "../src/air.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static air_t a;
static int played, last_note;
static float last_loud;
static void play(int n, float l, float p, int d) { (void)p; (void)d; played++, last_note = n, last_loud = l; }
static int send(int first, int second, int rssi, int who, const char *name, long now)
{
    uint8_t b[80] = {(uint8_t)first, (uint8_t)second, (uint8_t)rssi, (uint8_t)(rssi >> 8)};
    b[15] = (uint8_t)who;
    if (name) {
        b[37] = (uint8_t)strlen(name);
        memcpy(b + 38, name, strlen(name));
    }
    return air_packet(&a, b, 80, 300, now);
}

int main(void)
{
    int l[AIR_MAX];
    long t = 1000;
    air_start(&a, 7, t);
    OK(send(0x80, 0, -45, 1, "Cafe", t) == 1 && a.s[0].router && strcmp(a.s[0].name, "Cafe") == 0 && a.s[0].note < 6, "a beacon: a router with its name, low");
    OK(send(0x08, 1, -60, 2, NULL, t) == 1 && !a.s[1].router && a.s[1].note >= 6, "data to a router: a device, high");
    OK(send(0x08, 2, -46, 1, NULL, t) == 1 && air_list(&a, l) == 2 && l[0] == 0, "data from it: the same one; first heard, first listed");
    OK(!send(0xD4, 0, -40, 9, NULL, t) && !send(0x08, 0, 30, 9, NULL, t) && !send(0x0B, 0, -40, 9, NULL, t), "an acknowledgement, no level, another version: nothing");
    played = 0;
    air_tick(&a, t + 60, play);
    OK(played == 2 && last_loud > 0.2f, "one note each");
    air_tick(&a, t + 120, play);
    OK(played == 2, "then silence");
    for (int i = 0; i < 500; i++) send(0x08, 1, -60, 2, NULL, t + 130);
    air_tick(&a, t + 200, play);
    OK(played == 3 && last_note == a.s[1].note, "a flood is one loud note, not 500");
    send(0x80, 0, -45, 1, "Cafe", t + 210), air_tick(&a, t + 270, play);
    OK(last_note == a.s[0].note && last_loud < 0.1f, "a beacon is only a tick");
    float far, near;
    send(0x08, 1, -90, 3, NULL, t + 280), air_tick(&a, t + 340, play), far = last_loud;
    send(0x08, 1, -35, 4, NULL, t + 350), air_tick(&a, t + 410, play), near = last_loud;
    OK(near > 5 * far, "near is loud");
    air_only(&a, 1), played = 0;
    send(0x08, 1, -35, 4, NULL, t + 420), send(0x08, 1, -60, 2, NULL, t + 420), air_tick(&a, t + 480, play);
    OK(played == 1 && last_note == a.s[1].note, "only one of them");
    air_only(&a, 1);
    OK(!a.only, "and all again");
    int notes = 0;
    for (int i = 0; i < 4; i++) notes |= 1 << a.s[i].note;
    OK(__builtin_popcount((unsigned)notes) == 4, "each its own note");
    for (int i = 10; i < 60; i++) send(0x08, 1, -50, i, NULL, t + 500);
    OK(air_list(&a, l) == AIR_MAX, "a crowd: twelve, no more");
    air_tick(&a, t + 500 + AIR_GONE_MS + 100, play);
    OK(air_list(&a, l) == 0, "20 s silent: gone");
    air_start(&a, 8, t), send(0x08, 1, -60, 2, NULL, t);
    uint64_t one = a.s[0].id;
    air_start(&a, 9, t), send(0x08, 1, -60, 2, NULL, t);
    OK(one != a.s[0].id, "another start: the same device has another number");
    unsigned r = 1;
    for (int i = 0; i < 200000; i++) {
        uint8_t b[128];
        for (int k = 0; k < 128; k++) r = r * 1103515245u + 12345u, b[k] = (uint8_t)(r >> 16);
        if (i & 1) b[0] = 0x80, b[3] = 0xff, b[36] = 0;
        air_packet(&a, b, (int)(r >> 8) % 129, 1500, t + i / 10);
        if (i % 600 == 0) air_tick(&a, t + i / 10, play);
    }
    OK(air_list(&a, l) <= AIR_MAX, "200000 of noise: still here");
    printf("air: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
