/* The owner's Mac in the Profiler (docs/breach.md): its file, the break-in, then
 * the control list and the takeover. The Profiler owns the link's life: it calls
 * macui_open() when it opens, and macui_enter() when the Mac is chosen. */
#ifndef PLAYER_MAC_UI_H
#define PLAYER_MAC_UI_H

#include <stdint.h>

#include "input.h"

void macui_open(long now_ms);
void macui_close(void);
int macui_here(void);                    /* the Mac is on the line */
const char *macui_name(void);            /* "MacBook Air" */
const char *macui_brief(void);           /* one line about it, for the map */
int macui_mine(void);                    /* its gate is open */

/* Where reports go: gives the card's folder, or NULL when no card is in. */
void macui_card(const char *(*root)(void));

void macui_enter(long now_ms);
int macui_action(action_t a, long now_ms);   /* 1: back to the map */
int macui_takes_volume(void);            /* the volume keys belong to the screen now */
int macui_keeps_light(void);             /* thinking (5 min at most), or the takeover is on */
int macui_tick(long now_ms);             /* 1: something changed. Also when not entered */
int macui_wait_ms(void);
void macui_draw(void);
/* A small laptop, 15 x 10 times scale, its middle at x, y. */
void macui_icon(int x, int y, int scale, uint32_t c, uint32_t inside);

const char *macui_screen_name(void);     /* "mac:file", ":level", ":control", ":pick", ":show", or the puzzle's */
const char *macui_cursor_name(void);

#endif
