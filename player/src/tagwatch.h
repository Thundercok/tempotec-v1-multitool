/* Tag Watch: is a tracker tag travelling with you? The rule only, no I/O.
 *
 * Every couple of minutes it gets what the radio heard in a few seconds (a
 * "check"). A tag whose owner is away and that stays near is not enough: a
 * neighbour's lost keys do that all night. So it also has to come along when
 * the place changes. The V1 has no GPS; a place is known by the things in it
 * that keep one Bluetooth address (TVs, speakers, PCs). When most of those are
 * gone in two checks in a row, this is another place.
 *
 * What it cannot see: where fewer than three such things were heard, leaving
 * is not noticed. Tags of the first day that change their address (SmartTag)
 * are not followed. Nothing is written to a file. */
#ifndef PLAYER_TAGWATCH_H
#define PLAYER_TAGWATCH_H

#include "blescan.h"

#define TW_TAGS 24
#define TW_FIXED 24                /* things that mark a place */
#define TW_MIN_MS (10 * 60000L)    /* with you for this long, at least */
#define TW_MIN_CHECKS 4
#define TW_MISSED 3                /* so many checks without it: it was left behind */

typedef struct {
    uint8_t addr[6];
    uint8_t kind;
    uint8_t mine;                  /* the owner of the V1 said so */
    uint8_t alert;                 /* it travels with you */
    int8_t dbm;                    /* at the last check that heard it */
    int places, place;             /* how many it came along to; the last one */
    int checks, missed;
    long first_ms, last_ms;
} tw_tag_t;

typedef struct {
    tw_tag_t t[TW_TAGS];
    int n;
    struct { uint8_t addr[6]; uint8_t hits; } fix[TW_FIXED];
    int nfix, place, gone;         /* gone: checks in a row that look like elsewhere */
} tagwatch_t;

void tagwatch_init(tagwatch_t *w);
/* One check. Returns how many tags began to alert. */
int tagwatch_check(tagwatch_t *w, const blescan_t *b, long now_ms);
/* "It is mine": it never alerts. Off again: it starts over. */
void tagwatch_mine(tagwatch_t *w, int i, int on, long now_ms);
int tagwatch_alerts(const tagwatch_t *w);

#endif
