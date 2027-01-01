#include "tag_ui.h"

#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define VIS ((PART_END - PART_TOP) / PART_ROW2 - 1)  /* tags on the screen, under the switch */

static tagwatch_t w;
static blescan_t scan;
static int on, listening, busy, checks, cursor, top, ask, booting;
static uint8_t sel[6];             /* the tag the cursor is on */
static long now, next_at, heard_at;
static char why[64];               /* the last check failed: why */

int tagui_on(void)
{
    return on;
}

int tagui_listening(void)
{
    return listening;
}

void tagui_pause(void)
{
    if (!listening)
        return;
    blehw_stop();
    listening = 0;
    blescan_init(&scan);
    next_at = now + TAG_EVERY_MS / 4;
}

void tagui_set(int v, long now_ms)
{
    now = now_ms;
    if (!v)
        tagui_pause();
    on = v != 0;
    tagwatch_init(&w);
    blescan_init(&scan);
    checks = cursor = top = ask = booting = 0;
    why[0] = '\0';
    next_at = now;
}

void tagui_restore(void)
{
    tagui_set(1, 0);
    booting = 1;
}

static void place_cursor(void)
{
    if (cursor > 0) {
        int i = 0;
        while (i < w.n && memcmp(w.t[i].addr, sel, 6) != 0)
            i++;
        if (i < w.n)
            cursor = i + 1;
        else
            ask = 0;               /* it is gone: the question too */
    }
    if (cursor > w.n)
        cursor = w.n;
    if (cursor > 0)
        memcpy(sel, w.t[cursor - 1].addr, 6);
    int c = cursor > 0 ? cursor - 1 : 0;
    if (top > c)
        top = c;
    if (top < c - VIS + 1)
        top = c - VIS + 1;
}

void tagui_open(long now_ms)
{
    now = now_ms;
    cursor = top = ask = 0;
}

int tagui_action(action_t a, long now_ms, int *save)
{
    now = now_ms;
    if (a == ACT_BACK) {
        if (!ask)
            return 1;
        ask = 0;
    } else if (a == ACT_NEXT || a == ACT_PREV) {
        cursor = (cursor + (a == ACT_NEXT ? 1 : w.n)) % (w.n + 1);
        ask = 0;
        if (cursor > 0)
            memcpy(sel, w.t[cursor - 1].addr, 6);
        place_cursor();
    } else if (a == ACT_PLAYPAUSE && cursor == 0) {
        tagui_set(!on, now);
        *save = 1;
    } else if (a == ACT_PLAYPAUSE) {
        /* An alert comes up by itself, so the first Play may have been meant
         * for the music: it only asks. */
        if (w.t[cursor - 1].mine) {
            tagwatch_mine(&w, cursor - 1, 0, now);
        } else if (!ask) {
            ask = 1;
        } else {
            tagwatch_mine(&w, cursor - 1, 1, now);
            ask = 0;
        }
    }
    return 0;
}

static int check_done(void)
{
    int fresh = tagwatch_check(&w, &scan, now);
    checks++;
    why[0] = '\0';
    tagui_pause();
    next_at = heard_at + TAG_EVERY_MS;
    place_cursor();
    if (!fresh)
        return TAGUI_CHANGED;
    for (int i = 0; i < w.n; i++)
        if (w.t[i].alert && !w.t[i].missed) {
            cursor = i + 1;
            memcpy(sel, w.t[i].addr, 6);
        }
    ask = 0;
    place_cursor();
    return TAGUI_CHANGED | TAGUI_ALERT;
}

int tagui_tick(long now_ms, int radio_free)
{
    now = now_ms;
    if (!on)
        return 0;
    if (booting) {                 /* the start of the V1 has enough to do */
        booting = 0;
        next_at = now + TAG_BOOT_MS;
    }
    int was = busy;
    busy = !radio_free;
    if (busy) {
        tagui_pause();
        return was != busy ? TAGUI_CHANGED : 0;
    }
    if (!listening) {
        if (now < next_at)
            return was != busy ? TAGUI_CHANGED : 0;
        blescan_init(&scan);
        heard_at = now;
        if (blehw_start() != 0) {
            snprintf(why, sizeof why, "%s", blehw_error());
            next_at = now + TAG_EVERY_MS;
        } else {
            listening = 1;
        }
        return TAGUI_CHANGED;
    }
    int waking = blehw_starting();
    if (blehw_poll(&scan, now) < 0) {
        snprintf(why, sizeof why, "%s", blehw_error());
        tagui_pause();
        next_at = now + TAG_EVERY_MS;
        return TAGUI_CHANGED;
    }
    if (waking)
        heard_at = now;            /* the time counts once it listens */
    if (now - heard_at < TAG_LISTEN_MS)
        return 0;
    return check_done();
}

int tagui_wait_ms(void)
{
    if (!on)
        return 60000;
    if (listening)
        return 250;
    long d = next_at - now;
    return busy || d > 60000 ? 60000 : d < 5 ? 5 : (int)d;
}

static void label(const tw_tag_t *t, char *out, size_t cap)
{
    snprintf(out, cap, "%s %02X%02X", ble_kind_text(t->kind), t->addr[1], t->addr[0]);
}

static void span(char *out, size_t cap, long ms)
{
    long m = ms / 60000;
    if (m < 60)
        snprintf(out, cap, "%ld min", m);
    else
        snprintf(out, cap, "%ld h %ld min", m / 60, m % 60);
}

static void draw_tag(int y, int i)
{
    const tw_tag_t *t = &w.t[i];
    char l1[48], l2[64], a[24];
    label(t, l1, sizeof l1);
    if (ask && cursor == i + 1)
        snprintf(l2, sizeof l2, "Is it yours? Play: yes, Back: no");
    else if (t->mine)
        snprintf(l2, sizeof l2, "Yours, it never alerts");
    else if (t->missed) {
        span(a, sizeof a, now - t->last_ms);
        snprintf(l2, sizeof l2, "Last heard %s ago", a);
    } else {
        span(a, sizeof a, t->last_ms - t->first_ms);
        snprintf(l2, sizeof l2, t->places > 1 ? "With you %s, %d places" : "Here %s, one place", a, t->places);
    }
    draw_row2(y, cursor == i + 1, l1, l2, t->alert || (ask && cursor == i + 1) ? C_GOLD : C_MUTED,
              t->mine ? "MINE" : t->alert ? "ALERT" : "", t->alert ? C_GOLD : C_DIM);
}

void tagui_draw(void)
{
    char l[64], r[24] = "";
    int alerts = tagwatch_alerts(&w);
    gfx_clear(C_BG);
    draw_header("TAG WATCH");
    if (alerts)
        snprintf(l, sizeof l, alerts == 1 ? "A TAG TRAVELS WITH YOU" : "%d TAGS TRAVEL WITH YOU", alerts);
    else if (!on)
        snprintf(l, sizeof l, "OFF");
    else if (why[0])
        snprintf(l, sizeof l, "%s", why);
    else if (busy)
        snprintf(l, sizeof l, "WAITING: BLUETOOTH IS IN USE");
    else
        snprintf(l, sizeof l, "%d CHECK%s SO FAR", checks, checks == 1 ? "" : "S");
    if (cursor > 0)
        snprintf(r, sizeof r, "%d / %d", cursor, w.n);
    draw_info(l, alerts || why[0] ? C_GOLD : C_MUTED, r, C_DIM);
    draw_row2(PART_TOP, cursor == 0, "Watch for tags",
              !on ? "Warns when a tag follows you" :
              listening ? "Listening now" : "Listens 10 s every 2 min", C_MUTED,
              "", C_DIM);
    draw_switch(228, PART_TOP, PART_ROW2 - 1, on, cursor == 0);
    int y = PART_TOP + PART_ROW2;
    if (!w.n)
        draw_none(y, !on ? "Leave it on when you go out" :
                  checks ? "No tag without its owner" : "Nothing heard yet",
                  on ? "Tags near their owner are left out" : "It only listens and saves nothing");
    for (int k = 0; k < VIS && top + k < w.n; k++)
        draw_tag(y + k * PART_ROW2, top + k);
    if (w.n)
        draw_scroll(y, VIS * PART_ROW2, top, VIS, w.n);
    draw_help(cursor == 0 ? (on ? "PLAY: TURN OFF" : "PLAY: TURN ON") :
              w.t[cursor - 1].mine ? "PLAY: NOT MINE" : ask ? "PLAY: YES, IT IS MINE" :
              w.t[cursor - 1].alert ? "FIND IT WITH THE PROFILER" : "PLAY: IT IS MINE");
}

const char *tagui_cursor_name(void)
{
    static char s[48];
    if (cursor == 0 || cursor > w.n)
        return "Watch for tags";
    label(&w.t[cursor - 1], s, sizeof s);
    return s;
}

const char *tagui_state(void)
{
    return !on ? "Off" : tagwatch_alerts(&w) ? "A tag follows you" : "Watching";
}

blescan_t *tagui_scan(void)
{
    return &scan;
}

tagwatch_t *tagui_watch(void)
{
    return &w;
}
