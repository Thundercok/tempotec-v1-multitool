/* Wi-Fi by ear: every packet in the air on this channel is a short note. Each sender has a
 * note of its own, louder when it is near, in a place between left and right.
 *
 * Of a packet only its kind, its level and a number for its sender are looked at: the
 * address goes through a hash with a random start that is forgotten with the page. A
 * router's name comes from its beacon, which it sends to everybody. */
#ifndef PLAYER_AIR_H
#define PLAYER_AIR_H

#include <stdint.h>

#define AIR_MAX 12                     /* senders told apart */
#define AIR_SLOT_MS 60                 /* packets nearer than this are one note */
#define AIR_GONE_MS 20000L
#define AIR_TRAIL 72                   /* moments on the picture */
#define AIR_TRAIL_MS 110

typedef struct {
    uint64_t id;
    int router, note, rssi;            /* rssi: smoothed, dBm; id 0: nobody */
    float pan;
    char name[33];
    long first, last;
    unsigned packets, bytes;           /* since it was first heard */
    int beacons, data;                 /* waiting to be heard */
    float glow;                        /* 0..1, dies away: it has just spoken */
} air_sender_t;

typedef struct {
    air_sender_t s[AIR_MAX];
    uint64_t salt, only;               /* only this one is heard; 0: all */
    long slot, step;
    unsigned packets;
    float trail[AIR_TRAIL][15];        /* by note, the newest at `head` */
    int head;
} air_t;

void air_start(air_t *a, uint64_t salt, long now);
/* b: the packet from its 802.11 header on, n bytes of it, len its whole length.
 * 1: counted, 0: nothing of use. */
int air_packet(air_t *a, const uint8_t *b, int n, int len, long now);
/* Often. Calls play() for what was heard since; 1 when the picture moved on. */
int air_tick(air_t *a, long now, void (*play)(int note, float loud, float pan, int delay_ms));
/* The senders in the order they were first heard, so the rows stand still; how many. */
int air_list(const air_t *a, int out[AIR_MAX]);
void air_only(air_t *a, int i);        /* hear this one, or all again */

/* The radio: 0, or -1 when it cannot. Wi-Fi stays joined meanwhile. */
int air_open(void);
/* One packet; its length, 0: none now. *whole: before it was cut to cap. */
int air_read(uint8_t *b, int cap, int *whole);
void air_close(void);

#endif
