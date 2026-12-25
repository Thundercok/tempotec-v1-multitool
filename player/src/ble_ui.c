#include "ble_ui.h"

#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define VIS 5
#define SORT_MS 1000
#define HOLD_MS 3000               /* after a key the list keeps still */
#define SILENT_MS 6000             /* tags speak every 2 s */
#define N_HIST 100
#define HIST_MS 500

static blescan_t scan;
static int on, hunt, cursor, top, moved, sound = 1, trend, waking;
static uint8_t sel[6];             /* the row the cursor is on, once moved */
static ble_dev_t prey;             /* as last heard */
static uint8_t hist[N_HIST];       /* percent, newest last; 0 silent */
static long now, sort_at, hist_at, keep_until;
static char lost[64];              /* the radio went away: why */

int bleui_open(long now_ms)
{
    if (on)
        return 0;
    if (blehw_start() != 0)
        return -1;
    blescan_init(&scan);
    on = 1;
    hunt = cursor = top = moved = trend = 0;
    lost[0] = '\0';
    waking = blehw_starting();
    now = now_ms;
    sort_at = keep_until = 0;
    return 0;
}

void bleui_close(void)
{
    blegeiger_stop();
    blehw_stop();
    blescan_init(&scan);           /* nothing about others is kept */
    memset(&prey, 0, sizeof prey);
    on = hunt = 0;
}

int bleui_on(void)
{
    return on;
}

static void place_cursor(void)
{
    if (moved) {
        int i = blescan_find(&scan, sel);
        if (i >= 0)
            cursor = i;
    }
    if (cursor >= scan.n)
        cursor = scan.n ? scan.n - 1 : 0;
    if (top > cursor)
        top = cursor;
    if (top < cursor - VIS + 1)
        top = cursor - VIS + 1;
    if (top > scan.n - VIS)
        top = scan.n > VIS ? scan.n - VIS : 0;
    if (scan.n)
        memcpy(sel, scan.d[cursor].addr, 6);
}

static int silent(void)
{
    return now - prey.last_ms > SILENT_MS;
}

static void clicks(void)
{
    blegeiger_set(ble_dbm(&prey), hunt && !silent() && !lost[0]);
}

static void hunt_start(void)
{
    prey = scan.d[cursor];
    hunt = 1;
    trend = 0;
    memset(hist, 0, sizeof hist);
    hist_at = now;
    if (sound && blegeiger_start() != 0)
        sound = 0;
    clicks();
}

int bleui_action(action_t a, long now_ms)
{
    now = now_ms;
    if (hunt) {
        if (a == ACT_PLAYPAUSE) {
            sound = !sound;
            if (!sound)
                blegeiger_stop();
            else if (blegeiger_start() != 0)
                sound = 0;
            clicks();
        } else if (a == ACT_BACK) {
            blegeiger_stop();
            hunt = 0;
            moved = 1;
            memcpy(sel, prey.addr, 6);
            place_cursor();
        }
        return 0;
    }
    if (a == ACT_BACK) {
        bleui_close();
        return 1;
    }
    if (!scan.n)
        return 0;
    if (a == ACT_NEXT || a == ACT_PREV) {
        cursor = (cursor + (a == ACT_NEXT ? 1 : scan.n - 1)) % scan.n;
        moved = 1;
        memcpy(sel, scan.d[cursor].addr, 6);
        keep_until = now + HOLD_MS;
        place_cursor();
    } else if (a == ACT_PLAYPAUSE) {
        hunt_start();
    }
    return 0;
}

int bleui_tick(long now_ms)
{
    if (!on)
        return 0;
    now = now_ms;
    if (!lost[0] && blehw_poll(&scan, now) < 0) {
        snprintf(lost, sizeof lost, "%s", blehw_error());
        clicks();
        return 1;
    }
    int changed = 0;
    if (waking != blehw_starting()) {
        waking = blehw_starting();
        changed = 1;
    }
    if (hunt) {
        int i = blescan_find(&scan, prey.addr);
        if (i >= 0)
            prey = scan.d[i];
        clicks();
        if (now - hist_at >= HIST_MS) {
            hist_at = now;
            memmove(hist, hist + 1, N_HIST - 1);
            int p = silent() ? 0 : ble_percent(ble_dbm(&prey));
            hist[N_HIST - 1] = (uint8_t)(silent() ? 0 : p ? p : 1);
            /* against three to five seconds ago */
            int then = 0, k = 0;
            for (int j = N_HIST - 11; j < N_HIST - 5; j++)
                if (hist[j]) {
                    then += hist[j];
                    k++;
                }
            int d = k && !silent() ? p - then / k : 0;
            trend = d >= 5 ? 1 : d <= -5 ? -1 : 0;
            changed = 1;
        }
    }
    if (now - sort_at >= SORT_MS && now >= keep_until) {
        sort_at = now;
        blescan_expire(&scan, now, hunt ? prey.addr : NULL);
        blescan_sort(&scan);
        place_cursor();
        changed |= !hunt;
    }
    return changed;
}

int bleui_wait_ms(void)
{
    return hunt ? 50 : 250;
}

/* "12 min", or seconds under a minute */
static void ago(char *out, size_t cap, long ms)
{
    if (ms < 60000)
        snprintf(out, cap, "%ld s", ms / 1000);
    else
        snprintf(out, cap, "%ld min", ms / 60000);
}

static uint32_t heat(int pct)
{
    return pct >= 70 ? C_GOLD : pct >= 35 ? C_CYAN : C_BLUE;
}

static void draw_list_(void)
{
    int tags = 0;
    for (int i = 0; i < scan.n; i++)
        tags += scan.d[i].kind == BLE_TAG || scan.d[i].kind == BLE_SMARTTAG || scan.d[i].kind == BLE_TILE;
    char l[48], r[24] = "";
    snprintf(l, sizeof l, tags ? "%d AROUND YOU, %d %s" : "%d AROUND YOU", scan.n, tags,
             tags == 1 ? "TAG" : "TAGS");
    if (scan.n)
        snprintf(r, sizeof r, "%d / %d", cursor + 1, scan.n);
    if (!scan.n)
        snprintf(l, sizeof l, "NOTHING HEARD YET");
    draw_info(lost[0] ? lost : l, lost[0] ? C_GOLD : C_MUTED, r, C_DIM);
    if (!scan.n) {
        draw_none(PART_TOP, lost[0] ? "The radio stopped" :
                  blehw_starting() ? "Starting Bluetooth…" : "Listening…",
                  lost[0] ? "Go back and open it again" :
                  blehw_starting() ? "The first time takes 10 seconds" : "It only listens, it never connects");
        draw_help("");
        return;
    }
    for (int k = 0; k < VIS && top + k < scan.n; k++) {
        const ble_dev_t *d = &scan.d[top + k];
        char name[48], l2[64], right[16], t[16];
        int dbm = ble_dbm(d);
        ble_label(d, name, sizeof name);
        ago(t, sizeof t, now - d->first_ms);
        if (d->name[0] && d->kind)
            snprintf(l2, sizeof l2, "%s, %s, for %s", ble_near_text(dbm), ble_kind_text(d->kind), t);
        else
            snprintf(l2, sizeof l2, "%s, heard for %s", ble_near_text(dbm), t);
        snprintf(right, sizeof right, "%d", dbm);
        draw_row2(PART_TOP + k * PART_ROW2, top + k == cursor, name, l2,
                  d->kind == BLE_TAG ? C_GOLD : C_MUTED, right, heat(ble_percent(dbm)));
    }
    draw_scroll(PART_TOP, VIS * PART_ROW2, top, VIS, scan.n);
    draw_help("PLAY: HUNT IT DOWN");
}

static void draw_hunt(void)
{
    int quiet = silent(), dbm = ble_dbm(&prey), pct = quiet ? 0 : ble_percent(dbm);
    char s[64], t[16];
    snprintf(s, sizeof s, "CLICKS %s", sound ? "ON" : "OFF");
    draw_info("HUNTING", C_MUTED, s, sound ? C_CYAN : C_DIM);

    ble_label(&prey, s, sizeof s);
    text_mid_bold(&font_g11, 12, 62, 20, s, C_FG, 212);
    ago(t, sizeof t, quiet ? now - prey.last_ms : now - prey.first_ms);
    snprintf(s, sizeof s, quiet ? "%s, last heard %s ago" : "%s, heard for %s", ble_kind_text(prey.kind), t);
    text_mid(&font_g9, 12, 82, 16, s, C_MUTED, 212);

    gfx_text_scaled(&font_g11b, 12, 134, quiet ? "No signal" : ble_near_text(dbm),
                    quiet ? C_DIM : heat(pct), 2);
    text_mid_bold(&font_g11, 12, 142, 18,
                  lost[0] ? lost : quiet ? (now - prey.last_ms > 30000 ? "Off, or it changed address" : "Listening…") :
                  trend > 0 ? "Warmer" : trend < 0 ? "Colder" : "Steady",
                  trend > 0 && !quiet ? C_GOLD : C_SOFT, 212);
    if (!quiet) {
        snprintf(s, sizeof s, "%d dBm", dbm);
        text_mid_right(&font_g9, 228, 142, 18, s, C_MUTED);
    }

    for (int i = 0; i < 24; i++)
        gfx_rect(12 + i * 9, 166, 7, 20, i * 100 < pct * 24 ? heat(i * 100 / 24) : C_TRACK);

    int y = 196, h = 88;
    gfx_rect(12, y, 216, h, C_WELL);
    for (int i = 1; i < 4; i++)
        gfx_rect(12, y + h * i / 4, 216, 1, C_GRID);
    for (int i = 0; i < N_HIST; i++) {
        int bar = hist[i] * (h - 4) / 100;
        if (hist[i]) {                        /* a line over a soft fill, as on the Battery screen */
            gfx_rect(20 + i * 2, y + h - bar - 1, 2, bar + 1, C_TRACK);
            gfx_rect(20 + i * 2, y + h - bar - 1, 2, 2, heat(hist[i]));
        }
    }
    draw_help(sound ? "PLAY: CLICKS OFF" : "PLAY: CLICKS ON");
}

void bleui_draw(void)
{
    gfx_clear(C_BG);
    draw_header("BT RADAR");
    if (hunt)
        draw_hunt();
    else
        draw_list_();
}

const char *bleui_screen_name(void)
{
    return hunt ? "radar:hunt" : "radar";
}

const char *bleui_cursor_name(void)
{
    static char s[48];
    s[0] = '\0';
    if (hunt)
        ble_label(&prey, s, sizeof s);
    else if (scan.n)
        ble_label(&scan.d[cursor], s, sizeof s);
    return s;
}

blescan_t *bleui_scan(void)
{
    return &scan;
}

int bleui_trend(void)
{
    return trend;
}
