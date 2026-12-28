/* The safe of the 2FA Vault: locked by a knock on the V1's keys (which key, and the
 * pauses between), wrong knocks cost time, and it locks itself after two minutes. */
#ifndef PLAYER_SAFE_UI_H
#define PLAYER_SAFE_UI_H

#include "input.h"
#include "keysafe.h"

#define SAFE_IDLE_MS 120000L
#define SAFE_PAUSE_MS 600L             /* from one press to the next: a pause in the knock */

int safeui_exists(void);
int safeui_open(void);                 /* 1: unlocked, the logins below are there */
const ks_entry_t *safeui_get(int i);   /* NULL past the end */
int safeui_count(void);
void safeui_lock(void);

/* The page has the keys: a knock is asked for, or being set. Volume too. */
int safeui_busy(void);
void safeui_ask(void);                 /* to unlock */
/* A new safe with these logins, or a new knock for the open one (n -1). */
void safeui_set(const ks_entry_t *e, int n);
/* Puts these into the open safe too; the same name is replaced. 0, -1: full. */
int safeui_add(const ks_entry_t *e, int n);

int safeui_action(action_t a, long at_ms, int repeats);      /* 1: leave the page */
int safeui_tick(long now_ms, long last_key_ms);              /* 1: draw again */
void safeui_draw(void);
const char *safeui_say(void);          /* news once, or NULL */

#endif
