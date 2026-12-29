/* A passkey (FIDO2, CTAP 2.0) as the V1 has them: what a browser asks over USB, and the
 * answers. Two layers without any device in them: the 64-byte reports (CTAPHID), and the
 * commands inside. Who is asked, and where the keys are, comes in from outside. */
#ifndef PLAYER_CTAP_H
#define PLAYER_CTAP_H

#include <stddef.h>
#include <stdint.h>

#include "keysafe.h"

#define CTAP_MSG 2048                  /* the longest request or answer */

enum { PK_CREATE, PK_LOGIN, PK_TOUCH };
enum { PK_YES, PK_NO, PK_CANCEL, PK_TIMEOUT };

typedef struct {
    /* Shows it on the V1 and waits. PK_YES: Play was pressed. There is no lock on the V1 (its
     * owner's wish), yet the answers say "verified": sites want that for a passkey. */
    int (*ask)(int kind, const char *site, const char *user);
    /* After a yes: the passkeys of this site. Returns how many. */
    int (*find)(const char *site, ks_pk_t *out, int max);
    int (*pick)(const ks_pk_t *p, int n);     /* which account: 0..n-1, or -1 */
    int (*known)(const uint8_t id[KS_PK_ID]);     /* 0: it was removed. Asks nobody */
    int (*save)(const ks_pk_t *p);            /* kept for good: 0 */
    void (*random)(uint8_t *b, size_t n);
    uint8_t device[32];                /* this V1's own secret: marks the ids it gave out */
} ctap_env_t;

/* One command with its CBOR to one status byte with its CBOR. Returns the length. */
size_t ctap_command(const ctap_env_t *env, const uint8_t *in, size_t n, uint8_t out[CTAP_MSG]);

/* ---- CTAPHID ---- */

typedef struct {
    void (*send)(void *ctx, const uint8_t report[64]);
    void (*run)(void *ctx, const uint8_t *msg, size_t n);     /* a command came in: answer with chid_done() */
    void (*cancel)(void *ctx);
    void *ctx;
    uint32_t next, cid, busy;          /* the next channel; whose message comes in; whose runs */
    uint8_t cmd, seq, msg[CTAP_MSG];
    size_t want, got;
    long at, alive;
} chid_t;

void chid_init(chid_t *c);
void chid_report(chid_t *c, const uint8_t r[64], long now_ms);
void chid_tick(chid_t *c, long now_ms, int asking);           /* often: keeps the browser waiting */
void chid_done(chid_t *c, const uint8_t *msg, size_t n);

#endif
