/* The V1 as a USB keyboard, for a moment: switched on beside ADB when a page needs it
 * (tools/device/v1-hid), off again a little after. The switch makes the USB link drop
 * for a second or two; it and the typing are on a thread of their own. */
#ifndef PLAYER_USBKEY_H
#define PLAYER_USBKEY_H

#include "ducky.h"

typedef enum { UK_OFF, UK_STARTING, UK_READY, UK_TYPING, UK_STOPPING, UK_FAILED } uk_state_t;
#define UK_EVENTS 400
#define UK_LINGER_MS 20000L            /* stays on this long after the page was left */

void uk_want(int on);                  /* a page needs it, or no longer */
void uk_drop(void);                    /* off at once: something else needs the USB port */
uk_state_t uk_state(void);
const char *uk_why(void);              /* after UK_FAILED */
int uk_tick(long now_ms);              /* call often; 1: the state changed */
/* Collects keys for uk_send(); use as a ducky_emit_fn. */
int uk_add(void *ctx, const ducky_event_t *ev);
void uk_clear(void);
int uk_send(void);                     /* types them. -1: not ready */

/* tests, host only: how many keys were sent, and to fake a state */
int uk_sent(void);
void uk_sim(uk_state_t s);

#endif
