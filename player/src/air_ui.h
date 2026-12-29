/* Deck > Wi-Fi sound: air.h with a page and the headphones. */
#ifndef PLAYER_AIR_UI_H
#define PLAYER_AIR_UI_H

#include "input.h"

void airui_open(long now_ms);
void airui_close(void);
int airui_on(void);
int airui_action(action_t a);          /* 1: leave the page */
int airui_tick(long now_ms);           /* 1: draw again. Goes on with the screen dark */
void airui_draw(void);
const char *airui_cursor_name(void);
#define AIRUI_WAIT_MS 25

/* tests: a packet as the radio would give it */
void airui_sim(const unsigned char *b, int n, int len, long now_ms);

#endif
