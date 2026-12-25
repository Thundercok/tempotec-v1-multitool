#include "prof_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define SORT_MS 1000
#define HOLD_MS 3000               /* after a key the order keeps still */
#define SILENT_MS 6000
#define GLITCH_MS 280
#define ROW_MS 70                  /* the file writes itself, row by row */
#define SLOTS 32                   /* directions on the map */
#define CX 120
#define CY 143
#define N_LOG 3

static blescan_t scan;
static int on, target, cursor, moved, sound, waking;
static uint8_t sel[6];
static ble_dev_t prey;
static long now, sort_at, keep_until, glitch_at, opened_at;
static char lost[64];
static struct { uint8_t addr[6], slot, used; } spot[BLE_MAX];
static struct { uint8_t act; long at; } hist[N_LOG];      /* newest first */
static int n_hist;

int profui_open(long now_ms)
{
    if (on)
        return 0;
    if (blehw_start() != 0)
        return -1;
    blescan_init(&scan);
    memset(spot, 0, sizeof spot);
    on = 1;
    target = cursor = moved = sound = n_hist = 0;
    lost[0] = '\0';
    waking = blehw_starting();
    now = glitch_at = now_ms;
    sort_at = keep_until = 0;
    return 0;
}

void profui_close(void)
{
    if (!on)
        return;
    blegeiger_stop();
    blehw_stop();
    blescan_init(&scan);           /* nothing about others is kept */
    memset(&prey, 0, sizeof prey);
    memset(spot, 0, sizeof spot);
    memset(sel, 0, sizeof sel);
    memset(hist, 0, sizeof hist);
    on = target = n_hist = 0;
}

int profui_on(void)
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
    if (scan.n)
        memcpy(sel, scan.d[cursor].addr, 6);
}

static int silent(void)
{
    return now - prey.last_ms > SILENT_MS;
}

static void clicks(void)
{
    blegeiger_set(ble_dbm(&prey), target && !silent() && !lost[0]);
}

static void log_state(void)
{
    if (!prey.act || (n_hist && hist[0].act == prey.act))
        return;
    memmove(hist + 1, hist, sizeof hist - sizeof hist[0]);
    hist[0].act = prey.act;
    hist[0].at = now;
    if (n_hist < N_LOG)
        n_hist++;
}

int profui_action(action_t a, long now_ms)
{
    now = now_ms;
    if (target) {
        if (a == ACT_PLAYPAUSE) {
            sound = !sound;
            if (!sound)
                blegeiger_stop();
            else if (blegeiger_start() != 0)
                sound = 0;
            clicks();
        } else if (a == ACT_BACK) {
            blegeiger_stop();
            sound = target = 0;
            moved = 1;
            memcpy(sel, prey.addr, 6);
            place_cursor();
            glitch_at = now;
        }
        return 0;
    }
    if (a == ACT_BACK) {
        profui_close();
        return 1;
    }
    if (!scan.n)
        return 0;
    if (a == ACT_NEXT || a == ACT_PREV) {
        cursor = (cursor + (a == ACT_NEXT ? 1 : scan.n - 1)) % scan.n;
        moved = 1;
        memcpy(sel, scan.d[cursor].addr, 6);
        keep_until = now + HOLD_MS;
        glitch_at = now;
    } else if (a == ACT_PLAYPAUSE) {
        prey = scan.d[cursor];
        target = 1;
        n_hist = 0;
        glitch_at = opened_at = now;
        log_state();
    }
    return 0;
}

static int moving(void)
{
    return now - glitch_at < GLITCH_MS || (target && now - opened_at < ROW_MS * (PROF_ROWS + N_LOG + 1));
}

int profui_tick(long now_ms)
{
    if (!on)
        return 0;
    now = now_ms;
    if (!lost[0] && blehw_poll(&scan, now) < 0) {
        snprintf(lost, sizeof lost, "%s", blehw_error());
        clicks();
        return 1;
    }
    int changed = scan.n > 0;                    /* the lines run */
    if (waking != blehw_starting()) {
        waking = blehw_starting();
        changed = 1;
    }
    if (target) {
        int i = blescan_find(&scan, prey.addr);
        if (i >= 0)
            prey = scan.d[i];
        log_state();
        clicks();
    }
    if (now - sort_at >= SORT_MS && now >= keep_until) {
        sort_at = now;
        blescan_expire(&scan, now, target ? prey.addr : NULL);
        blescan_sort(&scan);
        place_cursor();
        changed = 1;
    }
    return changed;
}

int profui_wait_ms(void)
{
    return moving() ? 50 : 150;
}

static void ago(char *out, size_t cap, long ms)
{
    if (ms < 60000)
        snprintf(out, cap, "%ld s", ms / 1000);
    else
        snprintf(out, cap, "%ld min", ms / 60000);
}

static int add(prof_row_t *r, int n, const char *what, const char *val)
{
    if (n >= PROF_ROWS)
        return n;
    snprintf(r[n].what, sizeof r[n].what, "%s", what);
    snprintf(r[n].val, sizeof r[n].val, "%s", val);
    return n + 1;
}

int prof_rows(const ble_dev_t *d, long now_ms, prof_row_t *r)
{
    char s[40], t[16];
    int n = 0;
    if (d->name[0] && d->kind)                   /* else the kind is its name */
        n = add(r, n, "Kind", ble_kind_text(d->kind));
    if (ble_is_tag(d->kind) || d->kind == BLE_FINDMY)
        n = add(r, n, "Owner", d->kind == BLE_TILE ? "Does not say" : d->away ? "Not near it" : "Near it");
    if (d->act)
        n = add(r, n, "State", ble_act_text(d->act));
    if (d->wifi)                                 /* no such bit does not mean off */
        n = add(r, n, "Wi-Fi", "On");
    if (d->bat[0] && d->bat[1]) {
        snprintf(s, sizeof s, "%d%% and %d%%", d->bat[0] - 1, d->bat[1] - 1);
        n = add(r, n, "Battery", s);
    } else if (d->bat[0] || d->bat[1]) {
        snprintf(s, sizeof s, "%d%%, one side", (d->bat[0] ? d->bat[0] : d->bat[1]) - 1);
        n = add(r, n, "Battery", s);
    }
    if (d->bat[2]) {
        snprintf(s, sizeof s, "%d%%", d->bat[2] - 1);
        n = add(r, n, "Case", s);
    }
    if (d->says & BLE_SAYS_AIRPLAY)
        n = add(r, n, "AirPlay", "Takes a stream");
    if (d->says & BLE_SAYS_HOTSPOT)
        n = add(r, n, "Hotspot", "Offers one");
    if (d->says & BLE_SAYS_HANDOFF)
        n = add(r, n, "Handoff", "On");
    n = add(r, n, "Address", d->random && (d->addr[5] & 0xc0) != 0xc0 ? "Changes, hard to follow" :
                             "Stays, can be followed");
    ago(t, sizeof t, now_ms - d->first_ms);
    snprintf(s, sizeof s, "%s, %u messages", t, d->seen);
    return add(r, n, "Heard for", s);
}

/* ---- drawing ---- */

/* Every `gap`th pixel of a line; `run` moves them along it. */
static void wire(int x0, int y0, int x1, int y1, uint32_t c, int gap, int run)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x1 > x0 ? 1 : -1, sy = y1 > y0 ? 1 : -1, e = dx - dy;
    for (int i = 0;; i++) {
        if ((i + gap - run % gap) % gap == 0)
            gfx_rect(x0, y0, 1, 1, c);
        if (x0 == x1 && y0 == y1)
            return;
        int e2 = 2 * e;
        if (e2 > -dy) {
            e -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            e += dx;
            y0 += sy;
        }
    }
}

/* Big letters that come apart for a moment when something new is chosen. */
static void glitch(int x, int y, const char *s, uint32_t c, int scale)
{
    long t = now - glitch_at;
    if (t >= 0 && t < GLITCH_MS) {
        int k = 1 + (int)((GLITCH_MS - t) / 70);
        gfx_text_scaled(&font_g11b, x - k, y, s, C_TRACK, scale);
        gfx_text_scaled(&font_g11b, x + k, y + (t / 50 & 1), s, C_ACCENT, scale);
    }
    gfx_text_scaled(&font_g11b, x, y, s, c, scale);
}

static int lone(const ble_dev_t *d)              /* a tag without its owner */
{
    return ble_is_tag(d->kind) && d->away;
}

static uint32_t colour(const ble_dev_t *d)
{
    return lone(d) ? C_WARN : ble_in_use(d->act) ? C_GOLD : C_FG;
}

/* A device keeps the direction it got when it was first drawn: the free one
 * farthest from the others. */
static int slot_of(const ble_dev_t *d)
{
    unsigned taken = 0;
    int room = -1;
    for (int i = 0; i < BLE_MAX; i++) {
        if (spot[i].used && memcmp(spot[i].addr, d->addr, 6) == 0)
            return spot[i].slot;
        if (spot[i].used && blescan_find(&scan, spot[i].addr) < 0)
            spot[i].used = 0;
        if (spot[i].used)
            taken |= 1u << spot[i].slot;
        else if (room < 0)
            room = i;
    }
    int s = 0, best = -1;
    for (int i = 0; i < SLOTS; i++) {
        int c = (d->addr[0] + i) % SLOTS, gap = 0;       /* a different start for each */
        while (gap < SLOTS / 2 && !(taken >> ((c + gap) % SLOTS) & 1) &&
               !(taken >> ((c + SLOTS - gap) % SLOTS) & 1))
            gap++;
        if (gap > best) {
            best = gap;
            s = c;
        }
    }
    if (room >= 0) {
        memcpy(spot[room].addr, d->addr, 6);
        spot[room].slot = (uint8_t)s;
        spot[room].used = 1;
    }
    return s;
}

static void where(const ble_dev_t *d, int *x, int *y)
{
    float a = (float)slot_of(d) * 6.2831853f / SLOTS;
    int r = 24 + (100 - ble_percent(ble_dbm(d))) * 54 / 100;
    *x = CX + (int)(cosf(a) * (float)r * 1.2f);
    *y = CY + (int)(sinf(a) * (float)r);
}

static void corners(int x, int y, int r, uint32_t c)
{
    for (int i = 0; i < 4; i++) {
        int px = i & 1 ? x + r : x - r, py = i & 2 ? y + r : y - r;
        gfx_rect(i & 1 ? px - 4 : px, py, 5, 1, c);
        gfx_rect(px, i & 2 ? py - 4 : py, 1, 5, c);
    }
}

/* The one line about it on the map; NULL when it says nothing. */
static const char *brief(const ble_dev_t *d)
{
    static char s[40];
    int b = d->bat[0] && (!d->bat[1] || d->bat[0] < d->bat[1]) ? d->bat[0] : d->bat[1];
    if (lone(d))
        return "A tag without its owner";
    if (d->act)
        return ble_act_text(d->act);
    if (b || d->bat[2]) {
        snprintf(s, sizeof s, b ? "Battery %d%%" : "Case battery %d%%", (b ? b : d->bat[2]) - 1);
        return s;
    }
    return d->says & BLE_SAYS_AIRPLAY ? "Takes an AirPlay stream" : NULL;
}

/* Red and filled: in use. A triangle: a tag without its owner. Hollow: says
 * nothing about itself. */
static void node(int x, int y, const ble_dev_t *d, int r)
{
    gfx_rect(x - r - 1, y - r - 1, 2 * r + 3, 2 * r + 3, C_BG);
    if (lone(d)) {
        gfx_triangle((float)x + 0.5f, (float)(y - r - 1), (float)(x + r + 2), (float)(y + r + 1),
                     (float)(x - r - 1), (float)(y + r + 1), colour(d));
        return;
    }
    gfx_rect(x - r, y - r, 2 * r + 1, 2 * r + 1, colour(d));
    if (!brief(d))
        gfx_rect(x - r + 1, y - r + 1, 2 * r - 1, 2 * r - 1, C_BG);
}

static void draw_map(void)
{
    char s[64];
    int live = 0, run = (int)(now / 150);
    for (int i = 0; i < scan.n; i++)
        live += ble_in_use(scan.d[i].act);
    draw_header("PROFILER");
    snprintf(s, sizeof s, "%d SIGNAL%s", scan.n, scan.n == 1 ? "" : "S");
    if (lost[0] || !scan.n) {
        draw_info(lost[0] ? lost : "NOTHING HEARD YET", lost[0] ? C_GOLD : C_MUTED, "", C_DIM);
        draw_none(PART_TOP, lost[0] ? "The radio stopped" : blehw_starting() ? "Starting Bluetooth…" : "Listening…",
                  lost[0] ? "Go back and open it again" : blehw_starting() ? "The first time takes 10 seconds" :
                  "It only listens, it never connects");
        draw_help("");
        return;
    }
    draw_info("MIDDLE = NEAR, DIRECTION UNKNOWN", C_MUTED, s, C_DIM);
    int px = CX, py = CY;
    for (int i = scan.n - 1; i >= 0; i--) {
        int x, y, used = ble_in_use(scan.d[i].act);
        where(&scan.d[i], &x, &y);
        if (i == cursor) {
            px = x;
            py = y;
        } else {
            wire(CX, CY, x, y, used ? C_GOLD : C_BORDER, 4, used ? run : 0);
        }
    }
    wire(px, py, CX, CY, C_FG, 1, 0);
    for (int i = scan.n - 1; i >= 0; i--) {
        int x, y;
        where(&scan.d[i], &x, &y);
        node(x, y, &scan.d[i], i == cursor ? 4 : 3);
    }
    gfx_rect(CX - 11, CY - 8, 23, 17, C_FG);
    text_mid(&font_g9, CX - 6, CY - 8, 17, "V1", C_INK_DARK, 0);
    long t = now - glitch_at;
    corners(px, py, t >= 0 && t < GLITCH_MS ? 9 + (int)(GLITCH_MS - t) / 20 : 9, C_ACCENT);

    const ble_dev_t *d = &scan.d[cursor];
    char name[48];
    ui_focus_bar(0, 231, 240, PART_END - 231);
    ble_label(d, name, sizeof name);
    text_mid_bold(&font_g11, 12, 234, 20, name, C_ON, 164);
    snprintf(s, sizeof s, "%d dBm", ble_dbm(d));
    text_mid_right(&font_g9, 228, 234, 20, s, C_ON);
    text_mid(&font_g9, 12, 254, 18, brief(d) ? brief(d) : "Says nothing about itself",
             lone(d) || ble_in_use(d->act) ? C_ON_ACC : C_ON_SOFT, 216);
    snprintf(s, sizeof s, live ? "%s. %d in use around you" : "%s", ble_near_text(ble_dbm(d)), live);
    text_mid(&font_g9, 12, 272, 18, s, C_ON_SOFT, 216);
    draw_help("PLAY: OPEN ITS FILE");
}

static void draw_target(void)
{
    char s[64], t[16];
    int quiet = silent(), dbm = ble_dbm(&prey), pct = quiet ? 0 : ble_percent(dbm);
    draw_header("TARGET");
    snprintf(s, sizeof s, "%d dBm", dbm);
    draw_info(sound ? "CLICKS ON" : "CLICKS OFF", C_MUTED, quiet ? "NO SIGNAL" : s, C_DIM);
    ble_label(&prey, s, sizeof s);
    text_mid_bold(&font_g11, 12, 60, 20, s, C_FG, 216);
    const char *big = lost[0] ? "Offline" : quiet ? "Gone quiet" : prey.act ? ble_act_text(prey.act) : ble_near_text(dbm);
    int fits = gfx_text_width(&font_g11b, big) * 2 <= 212;
    glitch(12, fits ? 105 : 100, big, quiet ? C_DIM : colour(&prey), fits ? 2 : 1);
    for (int i = 0; i < 36; i++)
        gfx_rect(12 + i * 6, 113, 4, 7, i * 100 < pct * 36 ? colour(&prey) : C_TRACK);

    prof_row_t r[PROF_ROWS];
    int n = prof_rows(&prey, now, r), y = 124, shown = (int)((now - opened_at) / ROW_MS);
    for (int i = 0; i < n && i < shown && y + FACT_H <= PART_END; i++, y += FACT_H)
        draw_fact(y, r[i].what, r[i].val, C_FG);
    if (n_hist > 1 && shown > n && y + HEAD_H + 2 * FACT_H <= PART_END) {
        draw_head(y, "BEFORE");
        y += HEAD_H;
        for (int i = 1; i < n_hist && y + FACT_H <= PART_END; i++, y += FACT_H) {
            ago(t, sizeof t, now - hist[i].at);
            snprintf(s, sizeof s, "%s ago", t);
            draw_fact(y, ble_act_text(hist[i].act), s, C_FG);
        }
    }
    draw_help(sound ? "PLAY: CLICKS OFF" : "PLAY: FIND IT BY EAR");
}

void profui_draw(void)
{
    gfx_clear(C_BG);
    if (target)
        draw_target();
    else
        draw_map();
}

const char *profui_screen_name(void)
{
    return target ? "profiler:target" : "profiler";
}

const char *profui_cursor_name(void)
{
    static char s[48];
    s[0] = '\0';
    if (target)
        ble_label(&prey, s, sizeof s);
    else if (scan.n)
        ble_label(&scan.d[cursor], s, sizeof s);
    return s;
}

blescan_t *profui_scan(void)
{
    return &scan;
}

int profui_changes(void)
{
    return n_hist;
}
