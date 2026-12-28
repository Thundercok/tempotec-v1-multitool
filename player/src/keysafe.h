/* The logins on the V1: what they are, how they are typed, and the safe they are in.
 *
 * One a line, in logins.txt or vault.txt on the card, fields split by a tab or " | ":
 *     name | user | password | 2FA secret | steps
 * steps say what each press of Play types, split by ";". {user} {pass} {code} {tab}
 * {enter} {wait} (half a second) stand for those, the rest is typed as it is:
 *     Lab | an | s3cret | JBSWY3DPEHPK3PXP | ssh an@lab{enter};{pass}{enter};{code}{enter}
 * Without steps: user, tab, password, Enter; then the code, Enter. vault.txt keeps its
 * own form (name | secret | issuer), codes only.
 *
 * The safe is a file on the internal flash: ChaCha20, HMAC-SHA256 over all of it, the
 * keys from the knock by PBKDF2. It keeps out who finds the V1. It does not keep out
 * who can copy the flash and has a graphics card: a knock is short. */
#ifndef PLAYER_KEYSAFE_H
#define PLAYER_KEYSAFE_H

#include <stddef.h>
#include <stdint.h>

#include "ducky.h"

#define KS_MAX 24
#define KS_TEXT_MAX 24000
#define KS_MIN_KNOCK 6                 /* presses */
#define KS_MAX_KNOCK 24
#define KS_ITER 12000                  /* about a second on the V1 */

typedef struct {
    char name[32], user[64], pass[96], secret[64], steps[192];
} ks_entry_t;

/* A passkey: one site, one account, one key of its own. */
#define KS_PK_MAX 32
#define KS_PK_ID 32
typedef struct {
    char site[64], user[64], shown[64];
    uint8_t uid[64], id[KS_PK_ID], key[32];
    int uid_n;
} ks_pk_t;
/* In the safe's text they are lines of their own, which ks_parse() passes over. */
int ks_pk_parse(const char *text, ks_pk_t *out, int max);
int ks_pk_format(const ks_pk_t *p, int n, char *out, size_t cap);     /* length, -1: does not fit */

/* Reads what is in one text. Returns how many were added after out[n]. */
int ks_parse(const char *text, int codes_only, ks_entry_t *out, int n, int max);
/* All of them as one text, for the safe. -1: does not fit. */
int ks_format(const ks_entry_t *e, int n, char *out, size_t cap);

int ks_steps(const ks_entry_t *e);     /* presses of Play from start to end */
/* What press `step` types, in words: "User and password". */
void ks_step_name(const ks_entry_t *e, int step, char *out, size_t cap);
int ks_needs_code(const ks_entry_t *e, int step);
/* emit gets each key (or a wait) in order. 0; -1 when a letter has no key on a US
 * keyboard: then nothing was typed. */
int ks_type(const ks_entry_t *e, int step, int code, ducky_emit_fn emit, void *ctx);

/* The safe. out has room for n + KS_OVER; returns its length. rnd: 28 random bytes. */
#define KS_OVER 68
size_t ks_seal(const char *text, size_t n, const char *knock, unsigned iter, const uint8_t rnd[28], uint8_t *out);
/* Length of the text in out (a 0 after it), or -1: the wrong knock, or a changed file. */
int ks_open(const uint8_t *safe, size_t n, const char *knock, char *out, size_t cap);

/* How long to wait after `wrong` wrong knocks in a row, in seconds. */
unsigned ks_wait_s(int wrong);

/* parts, for the tests */
void ks_hmac(const uint8_t *key, size_t kn, const uint8_t *a, size_t an, const uint8_t *b, size_t bn, uint8_t out[32]);
void ks_pbkdf2(const char *pass, const uint8_t *salt, size_t sn, unsigned iter, uint8_t *out, size_t n);
void ks_chacha20(const uint8_t key[32], uint32_t ctr, const uint8_t nonce[12], uint8_t *b, size_t n);
void ks_wipe(void *p, size_t n);

#endif
