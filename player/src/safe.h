/* What the V1 keeps for its owner: logins and passkeys, in one file of the settings folder
 * on the internal memory. There is no lock on it, by the owner's wish (2026-12-29: nothing
 * to remember): who has the V1 can use them. The file only is not plain text, so that a
 * search through the memory does not show a password. */
#ifndef PLAYER_SAFE_H
#define PLAYER_SAFE_H

#include "keysafe.h"

int safe_exists(void);
int safe_count(void);
const ks_entry_t *safe_get(int i);     /* NULL past the end */
/* The same name is replaced. 0 and written; -1: full, or the file cannot be written or read. */
int safe_add(const ks_entry_t *e, int n);

int safe_pk_count(void);
const ks_pk_t *safe_pk_get(int i);
/* One account of a site has one passkey: a new one takes the old one's place. */
int safe_pk_add(const ks_pk_t *p);
int safe_pk_remove(int i);

void safe_forget(void);                /* out of memory; it is read again when needed */

#endif
