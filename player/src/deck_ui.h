/* Two pages of the Deck: Scripts (deck.h) and Recover files (recover.h). */
#ifndef PLAYER_DECK_UI_H
#define PLAYER_DECK_UI_H

#include "input.h"
#include "recover.h"

void deckui_set_card(const char *root);

/* typed: the names of the scripts that type on a computer (ducky.h), after the V1's own. */
void scriptui_open(const char (*typed)[48], int n_typed);
int scriptui_action(action_t a);       /* 1: leave the page, a script goes on; 2 + i: open typed[i] */
void scriptui_draw(void);
const char *scriptui_state(void);      /* for the list: "3 scripts", "Running" */

void recui_open(void);
int recui_action(action_t a);
void recui_draw(void);
const char *recui_state(void);

int deckui_tick(long now_ms, int page_open);     /* 1: draw again */
const char *deckui_say(void);          /* news once, or NULL */
const char *deckui_cursor_name(int recover);
const char *deckui_busy(void);         /* what runs behind, for Home; "" */

/* tests */
void recui_show(const rv_source_t *s, int n, const rv_info_t *i);

#endif
