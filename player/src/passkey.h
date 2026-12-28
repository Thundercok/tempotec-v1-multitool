/* The V1 as a security key: a site asks over the cable, the V1 shows which one, Play says
 * yes. The protocol is ctap.h, the keys are in the safe (safe_ui.h), the USB side is
 * switched by usbkey.h. The cable has a thread of its own and a command another; both
 * only ask, everything that is decided happens here on the page. */
#ifndef PLAYER_PASSKEY_H
#define PLAYER_PASSKEY_H

#include "input.h"
#include "ctap.h"

#define PK_ASK_MS 90000L               /* how long a question stays */
#define PK_DEAF_MS 700L                /* Play just after it came up was meant for something else */

void passkey_open(void);
int passkey_action(action_t a, long at_ms, int repeats);     /* 1: leave the page */
void passkey_draw(void);
/* Call often. 1: draw again; 2: a site asks, bring the page up. */
int passkey_tick(long now_ms, int page_open);
const char *passkey_say(void);
const char *passkey_cursor_name(void);
int passkey_count(void);
int passkey_asked(void);               /* a question is on the page */
void passkey_remove(void);             /* the marked one */

/* tests: a site asks, as if over the cable. Returns at once; the answer comes later. */
void passkey_sim(const uint8_t *cmd, size_t n);
int passkey_sim_answer(uint8_t *out, size_t *n);             /* 1: it is there */

#endif
