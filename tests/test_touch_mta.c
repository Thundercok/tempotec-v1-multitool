/* Host test for the V1's multi-touch protocol A reader (Rockbox patch,
 * firmware/target/hosted/hiby/tempotecv1/touch-mta.c).
 * Build and run: tests/test_touch_mta.sh */
#include <stdio.h>
#include <string.h>
#include <linux/input.h>
#include "touch-mta.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* Feed one event; remember the last finished frame. */
struct out { int frames; int down; int x; int y; };

static void ev(struct touch_mta *m, struct out *o, int type, int code, int value)
{
    if (touch_mta_event(m, type, code, value)) {
        o->frames++;
        o->down = m->down;
        o->x = m->x;
        o->y = m->y;
    }
}

static void contact(struct touch_mta *m, struct out *o, int id, int x, int y)
{
    ev(m, o, EV_ABS, ABS_MT_TRACKING_ID, id);
    ev(m, o, EV_ABS, ABS_MT_PRESSURE, 63);
    ev(m, o, EV_ABS, ABS_MT_TOUCH_MAJOR, 9);
    ev(m, o, EV_ABS, ABS_MT_POSITION_X, x);
    ev(m, o, EV_ABS, ABS_MT_POSITION_Y, y);
    ev(m, o, EV_SYN, SYN_MT_REPORT, 0);
}

static void end_frame(struct touch_mta *m, struct out *o)
{
    ev(m, o, EV_SYN, SYN_REPORT, 0);
}

/* What hyn_ts sends for "no finger": an empty contact, then the frame end. */
static void lift(struct touch_mta *m, struct out *o)
{
    ev(m, o, EV_SYN, SYN_MT_REPORT, 0);
    end_frame(m, o);
}

static void touch_then_lift(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    contact(&m, &o, 0, 120, 200);
    CHECK(o.frames == 0);           /* nothing until the frame ends */
    end_frame(&m, &o);
    CHECK(o.frames == 1 && o.down == 1 && o.x == 120 && o.y == 200);
    lift(&m, &o);
    CHECK(o.frames == 2 && o.down == 0);
}

/* Seen on the V1, 2026-12-07: each time the screen comes back on, hyn_ts
 * reports a contact at exactly (0,0) and never lifts it. */
static void ghost_at_origin_is_not_a_touch(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    lift(&m, &o);
    contact(&m, &o, 0, 0, 0);
    ev(&m, &o, EV_SYN, SYN_MT_REPORT, 0);   /* the trace had two of these */
    end_frame(&m, &o);
    CHECK(o.frames == 2 && o.down == 0);
}

static void ghost_does_not_release_a_real_touch_early(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    contact(&m, &o, 0, 30, 40);
    contact(&m, &o, 1, 0, 0);
    end_frame(&m, &o);
    CHECK(o.down == 1 && o.x == 30 && o.y == 40);
}

static void contact_without_position_is_ignored(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    ev(&m, &o, EV_ABS, ABS_MT_TRACKING_ID, 0);
    ev(&m, &o, EV_SYN, SYN_MT_REPORT, 0);
    end_frame(&m, &o);
    CHECK(o.frames == 1 && o.down == 0);
}

static void edge_but_not_origin_counts(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    contact(&m, &o, 0, 0, 150);
    end_frame(&m, &o);
    CHECK(o.down == 1 && o.x == 0 && o.y == 150);
}

/* A key device's SYN_REPORT (no SYN_MT_REPORT before it) is not a touch
 * frame and must leave the touch state alone. */
static void plain_syn_report_is_not_a_frame(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    contact(&m, &o, 0, 50, 60);
    end_frame(&m, &o);
    end_frame(&m, &o);
    CHECK(o.frames == 1 && o.down == 1);
}

static void tracking_id_minus_one_lifts(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    contact(&m, &o, 0, 50, 60);
    end_frame(&m, &o);
    ev(&m, &o, EV_ABS, ABS_MT_TRACKING_ID, -1);
    ev(&m, &o, EV_SYN, SYN_MT_REPORT, 0);
    end_frame(&m, &o);
    CHECK(o.frames == 2 && o.down == 0);
}

static void reset_lifts(void)
{
    struct touch_mta m; touch_mta_init(&m);
    struct out o; memset(&o, 0, sizeof o);
    contact(&m, &o, 0, 50, 60);
    touch_mta_init(&m);
    end_frame(&m, &o);
    CHECK(o.frames == 0 && m.down == 0);
}

int main(void)
{
#define RUN(t) do { int f = failures; t(); \
    printf("%s %s\n", failures == f ? "ok  " : "FAIL", #t); } while (0)
    RUN(touch_then_lift);
    RUN(ghost_at_origin_is_not_a_touch);
    RUN(ghost_does_not_release_a_real_touch_early);
    RUN(contact_without_position_is_ignored);
    RUN(edge_but_not_origin_counts);
    RUN(plain_syn_report_is_not_a_frame);
    RUN(tracking_id_minus_one_lifts);
    RUN(reset_lifts);
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
