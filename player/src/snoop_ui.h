/* The page of the Snoop log (snoop.h), and the look at the cable once a second behind it. */
#ifndef PLAYER_SNOOP_UI_H
#define PLAYER_SNOOP_UI_H

#include "input.h"

void snoopui_open(void);
int snoopui_action(action_t a, long now_ms);    /* 1: leave the page; the log goes on */
void snoopui_draw(long now_ms);
/* root: "" on the V1, a made-up /sys in the tests. 1: draw again. */
int snoopui_tick(const char *root, long now_ms, int page_open);
int snoopui_on(void);
int snoopui_dark(long now_ms);                  /* 1, once: started a moment ago, the light may go */
const char *snoopui_state(void);                /* for the list: "Watching", "Woken 2 times", "" */

#endif
