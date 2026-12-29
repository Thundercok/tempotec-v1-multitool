/* Snoop log: was the sleeping computer woken, when, and for how long? Told from the
 * USB link alone: a computer that sleeps suspends it, one that wakes sets it up again.
 *
 * It cannot tell who woke it. Macs also wake by themselves, for seconds (seen in
 * `pmset -g log` on 2026-12-22: 2 to 9 s), so what is shorter than SNOOP_SELF_S is only
 * counted, and up to SNOOP_SHORT_S it is called short. Nor can it tell a cable pulled
 * out from a computer that cut the power to its port.
 *
 * Only the arithmetic is here; the caller reads the link (usbplug.h) and the clock. */
#ifndef PLAYER_SNOOP_H
#define PLAYER_SNOOP_H

#define SNOOP_KEEP 40        /* events kept, the newest */
#define SNOOP_SELF_S 15
#define SNOOP_SHORT_S 60
#define SNOOP_OUT_S 3        /* the link is gone for a moment when a computer wakes */

typedef enum { SN_UNKNOWN, SN_AWAKE, SN_ASLEEP, SN_GONE } snoop_link_t;
typedef enum { SE_WAKE, SE_OUT } snoop_kind_t;
typedef struct { snoop_kind_t kind; long at, len; } snoop_event_t;     /* seconds; len -1: still so */

typedef struct {
    int on;
    snoop_link_t link;       /* what holds now; SN_UNKNOWN: nothing seen yet */
    long from, since, gone;  /* begun; link holds since; the link was first missing (0: it is there) */
    long end;                /* stopped, when !on */
    int slept;               /* it slept at least once */
    snoop_link_t was;        /* asleep or awake, whichever was seen last: a cable out does not change it */
    int woke;                /* awake now, and asleep before that */
    long asleep;             /* seconds, up to `since` */
    int wakes, selfs;        /* wakes of SNOOP_SELF_S and more; shorter ones */
    int n;
    snoop_event_t ev[SNOOP_KEEP];
} snoop_t;

void snoop_start(snoop_t *s, long now);
void snoop_stop(snoop_t *s, long now);
/* One look at the link. 1: something new to show. */
int snoop_step(snoop_t *s, snoop_link_t l, long now);
long snoop_asleep(const snoop_t *s, long now);       /* seconds slept in all */
/* The wake that goes on now, long enough to count, or -1: seconds it has lasted. */
long snoop_awake_now(const snoop_t *s, long now);

#endif
