#include "snoop.h"

#include <string.h>

void snoop_start(snoop_t *s, long now)
{
    memset(s, 0, sizeof *s);
    s->on = 1;
    s->from = s->since = now;
}

static void add(snoop_t *s, snoop_kind_t k, long at)
{
    if (s->n == SNOOP_KEEP)
        memmove(s->ev, s->ev + 1, --s->n * sizeof s->ev[0]);
    s->ev[s->n++] = (snoop_event_t){k, at, -1};
}

/* The event that is still going on, if there is one. */
static snoop_event_t *open_event(snoop_t *s)
{
    return s->n && s->ev[s->n - 1].len < 0 ? &s->ev[s->n - 1] : NULL;
}

static void leave(snoop_t *s, long at)
{
    snoop_event_t *e = open_event(s);
    if (s->link == SN_ASLEEP)
        s->asleep += at - s->since;
    if (e)
        e->len = at - e->at;
    else if (s->link == SN_AWAKE && s->woke)
        s->selfs++;                    /* never got as long as SNOOP_SELF_S */
}

static void enter(snoop_t *s, snoop_link_t l, long at)
{
    if (s->link != SN_UNKNOWN)
        leave(s, at);
    s->link = l;
    s->since = at;
    if (l == SN_ASLEEP)
        s->slept = 1;
    if (l == SN_AWAKE)
        s->woke = s->was == SN_ASLEEP;
    if (l != SN_GONE)
        s->was = l;
    if (l == SN_GONE)
        add(s, SE_OUT, at);
}

int snoop_step(snoop_t *s, snoop_link_t l, long now)
{
    if (!s->on || l == SN_UNKNOWN)
        return 0;
    if (l != SN_GONE) {
        s->gone = 0;
    } else if (s->link != SN_GONE) {
        if (!s->gone)
            s->gone = now ? now : 1;
        if (now - s->gone < SNOOP_OUT_S)
            return 0;
        enter(s, SN_GONE, s->gone);
        return 1;
    }
    if (l != s->link) {
        enter(s, l, now);
        return 1;
    }
    /* Awake after a sleep: an event once it is no blink. */
    if (l == SN_AWAKE && s->woke && !open_event(s) && now - s->since >= SNOOP_SELF_S) {
        add(s, SE_WAKE, s->since);
        s->wakes++;
        return 1;
    }
    return 0;
}

void snoop_stop(snoop_t *s, long now)
{
    if (!s->on)
        return;
    if (s->link == SN_ASLEEP)
        s->asleep += now - s->since;
    s->on = 0;
    s->end = now;
}

long snoop_asleep(const snoop_t *s, long now)
{
    return s->asleep + (s->on && s->link == SN_ASLEEP ? now - s->since : 0);
}

long snoop_awake_now(const snoop_t *s, long now)
{
    const snoop_event_t *e = s->n ? &s->ev[s->n - 1] : NULL;
    return e && e->kind == SE_WAKE && e->len < 0 ? (s->on ? now : s->end) - e->at : -1;
}
