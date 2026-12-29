/* The safe of the 2FA Vault: locked by a knock on the V1's keys (which key, and the
 * pauses between), wrong knocks cost time, and it locks itself after two minutes. Or, when
 * its owner wants that, no lock at all: it opens by itself for whoever has the V1. */
#ifndef PLAYER_SAFE_UI_H
#define PLAYER_SAFE_UI_H

#include "input.h"
#include "keysafe.h"

#define SAFE_IDLE_MS 120000L
#define SAFE_PAUSE_MS 600L             /* from one press to the next: a pause in the knock */

int safeui_exists(void);
int safeui_open(void);                 /* 1: unlocked, the logins below are there */
int safeui_bare(void);                 /* 1: it has no lock */
const ks_entry_t *safeui_get(int i);   /* NULL past the end */
int safeui_count(void);
void safeui_lock(void);
/* Whose page it is on ("2FA VAULT", "PASSKEY"), and what for ("google.com asks" or ""). */
void safeui_title(const char *page, const char *why);

/* Passkeys, in the same safe. Adding and removing write it again, on a thread. */
int safeui_pk_count(void);
const ks_pk_t *safeui_pk_get(int i);
int safeui_pk_add(const ks_pk_t *p);   /* 0: begun; -1: locked, busy or full */
int safeui_pk_remove(int i);
int safeui_saved(void);                /* the last of these: 1 still writing, 0 written, -1 not */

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
