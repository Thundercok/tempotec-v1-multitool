#include "snoop_ui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "gfx.h"
#include "snoop.h"
#include "ui_parts.h"
#include "ui_theme.h"
#include "usbplug.h"

#define FACTS 3
#define ROWS_Y (PART_TOP + FACTS * FACT_H)
#define VIS ((PART_END - ROWS_Y) / PART_ROW2)
#define DARK_MS 2500

static snoop_t log_;
static int top;                        /* the first event shown, the newest is 0 */
static long dark_at;

int snoopui_on(void) { return log_.on; }

void snoopui_open(void) { top = 0; }

int snoopui_action(action_t a, long now_ms)
{
    dark_at = 0;
    if (a == ACT_BACK)
        return 1;
    if (a == ACT_PLAYPAUSE && log_.on) {
        snoop_stop(&log_, now_ms / 1000);
    } else if (a == ACT_PLAYPAUSE) {
        snoop_start(&log_, now_ms / 1000);
        top = 0;
        dark_at = now_ms + DARK_MS;
    } else if (a == ACT_NEXT && top + VIS < log_.n) {
        top++;
    } else if (a == ACT_PREV && top > 0) {
        top--;
    }
    return 0;
}

int snoopui_dark(long now_ms)
{
    if (!dark_at || now_ms < dark_at)
        return 0;
    dark_at = 0;
    return log_.on;
}

static snoop_link_t look(const char *root)
{
    switch (usbplug_host(root)) {
    case UP_HOST_ENUM:
    case UP_HOST_CONFIGURED: return SN_AWAKE;
    case UP_HOST_SUSPENDED: return SN_ASLEEP;
    case UP_HOST_NONE: return SN_GONE;
    default: return SN_UNKNOWN;
    }
}

int snoopui_tick(const char *root, long now_ms, int open)
{
    static long looked = -1, drawn;
    long now = now_ms / 1000;
    if (!log_.on || now == looked)
        return 0;
    looked = now;
    int d = snoop_step(&log_, look(root), now);
    if (d && top > 0 && open)
        top = 0;
    if (d || (open && now - drawn >= 10)) {
        drawn = now;
        return 1;
    }
    return 0;
}

const char *snoopui_state(void)
{
    static char v[32];
    if (log_.wakes)
        snprintf(v, sizeof v, "Woken %d time%s", log_.wakes, log_.wakes == 1 ? "" : "s");
    else
        snprintf(v, sizeof v, "%s", log_.on ? "Watching" : "");
    return v;
}

static void span(long s, char *o, size_t cap)
{
    if (s < 60)
        snprintf(o, cap, "%ld s", s);
    else if (s < 3600)
        snprintf(o, cap, "%ld min", s / 60);
    else
        snprintf(o, cap, "%ld h %ld min", s / 3600, s / 60 % 60);
}

/* When it was, by the clock as it is set now; without one, how long ago. */
static void when(long at, long now, char *o, size_t cap)
{
    time_t t = time(NULL);
    struct tm tm;
    char a[24];
    if (t < 1700000000) {              /* nobody has set the clock since the start */
        span(now - at, a, sizeof a);
        snprintf(o, cap, "%s ago", a);
        return;
    }
    t -= now - at;
    localtime_r(&t, &tm);
    strftime(o, cap, "%H:%M", &tm);
}

void snoopui_draw(long now_ms)
{
    long now = now_ms / 1000, stop = log_.on ? now : log_.end;
    char v[48], w[24];
    gfx_clear(C_BG);
    draw_header("SNOOP LOG");
    if (!log_.from && !log_.on) {
        draw_info("WAS THE SLEEPING MAC WOKEN?", C_DIM, "", C_MUTED);
        draw_none(PART_TOP, "Leave the cable in", "Start it, then put the Mac to sleep");
        draw_help("PLAY: START");
        return;
    }
    span(stop - log_.from, v, sizeof v);
    draw_info(log_.on ? "WATCHING" : "STOPPED", log_.on ? C_GOLD : C_DIM, v, C_MUTED);
    draw_help(log_.on ? "PLAY: STOP" : "PLAY: START AGAIN");
    if (!log_.slept && !log_.n) {
        int bare = log_.link == SN_UNKNOWN;
        draw_none(PART_TOP, bare ? "Nothing on the cable" : log_.on ? "The Mac is still awake" : "The Mac never slept",
                  bare ? "Plug the V1 into the Mac" : log_.on ? "The log begins when it sleeps" : "So there is nothing to tell");
        return;
    }
    span(snoop_asleep(&log_, now), v, sizeof v);
    draw_fact(PART_TOP, "Asleep", v, C_FG);
    snprintf(v, sizeof v, "%d time%s", log_.wakes, log_.wakes == 1 ? "" : "s");
    draw_fact(PART_TOP + FACT_H, "Woken", log_.wakes ? v : "No", log_.wakes ? C_ACCENT : C_FG);
    snprintf(v, sizeof v, "%d time%s", log_.selfs, log_.selfs == 1 ? "" : "s");
    draw_fact(PART_TOP + 2 * FACT_H, "For a few seconds, by itself", log_.selfs ? v : "No", C_MUTED);
    if (!log_.n) {
        draw_none(ROWS_Y, "Nobody woke it", NULL);
        return;
    }
    for (int i = 0; i < VIS && top + i < log_.n; i++) {
        const snoop_event_t *e = &log_.ev[log_.n - 1 - top - i];
        long len = e->len < 0 ? stop - e->at : e->len;
        when(e->at, now, w, sizeof w);
        span(len, v, sizeof v);
        draw_row2(ROWS_Y + i * PART_ROW2, 0, w,
                  e->kind == SE_OUT ? "Cable out, or the Mac is off" : len <= SNOOP_SHORT_S ? "Short: may be by itself" : "Awake",
                  C_MUTED, v, e->len < 0 && log_.on ? C_GOLD : C_MUTED);
    }
    draw_scroll(ROWS_Y, VIS * PART_ROW2, top, VIS, log_.n);
}
