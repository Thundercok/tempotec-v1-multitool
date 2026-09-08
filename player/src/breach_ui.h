/* The break-in: a puzzle made from what runs on the owner's Mac (docs/breach.md).
 * Knows nothing about the link: it gets the nodes and a seed, takes keys and the
 * time, draws itself, and says what happened. The same seed, nodes and level give
 * the same puzzle. */
#ifndef PLAYER_BREACH_UI_H
#define PLAYER_BREACH_UI_H

#include <stddef.h>
#include <stdint.h>

#include "input.h"

#define BREACH_NODES 12
typedef struct {
    char name[24];                 /* UTF-8, "ControlCenter" */
    int port;                      /* 0: an app, not a port */
} breach_node_t;

typedef enum { BREACH_OFF, BREACH_PLAYING, BREACH_WON, BREACH_LOST } breach_state_t;

/* n: 4 to BREACH_NODES. level: 0 easy, 1 normal, 2 hard. 0, or -1 (bad input). */
int breach_start(uint32_t seed, const breach_node_t *nodes, int n, int level, long now_ms);
void breach_stop(void);
breach_state_t breach_state(void);          /* WON and LOST stay until breach_stop() */
/* 1: the player wants to leave (after WON or LOST, or gave up). */
int breach_action(action_t a, long now_ms);
int breach_tick(long now_ms);               /* 1: draw again */
int breach_wait_ms(void);                   /* until the next tick is wanted */
void breach_draw(void);                     /* the whole 240x320 screen */
/* The next line for the Mac, without "\n": "breach node 2 5 rapportd",
 * "breach trace 35". 0: none. start, won, lost and quit are not in here. */
int breach_say(char *out, size_t cap);
const char *breach_screen_name(void);       /* for tests: "breach:map", ... */

#endif
