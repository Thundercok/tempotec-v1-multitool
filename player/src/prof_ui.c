#include "prof_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "chime.h"
#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"
#include "wifi_ui.h"

#define SORT_MS 1000
#define HOLD_MS 3000               /* after a key the order keeps still */
#define SILENT_MS 6000
#define GLITCH_MS 280
#define ROW_MS 70                  /* the file writes itself, row by row */
#define SLOTS 32                   /* directions on the map */
#define CX 120
#define CY 143
#define N_LOG 3
#define N_AP 8                     /* networks on the map, the strongest */
#define AP_SCAN_MS 30000           /* a scan costs Bluetooth messages: every 8 s, one in seven */
#define AP_SCAN_OPEN_MS 10000      /* with the file of a network open */
#define N_EVENTS 7
#define WARM_MS 15000              /* all are new at first: not news */
#define NEWS_DBM -75               /* weaker ones come and go by themselves */
#define SETTLE_MS 1500             /* a state counts when it lasts */
#define STAY_MS 600000L
#define FLASH_MS 2500
#define N_PULSE 108
#define PULSE_MS 10000
#define FRAME_MS 50
#define N_FLY 32
#define FLY_MS 450                 /* a message on its way to the V1 */
#define HOP_UP_MS 160              /* its creature jumps */
#define SING_MS 300                /* a device sings no faster */
#define IDLE_MS 8000               /* no key for so long: it looks around by itself */
#define STAY_ON_MS 4500
#define TYPE_MS 14                 /* a letter */

enum { ON_PLACE, ON_BLE, ON_AP };  /* what the cursor, or the open file, is */

static blescan_t scan;
static int on, target, file, cursor, sound, waking;    /* cursor: 0 this place, then devices, networks */
static int sel_kind;
static uint8_t sel[6];
static ble_dev_t prey;
static long now, sort_at, keep_until, glitch_at, opened_at;
static char lost[64];
static struct { uint8_t addr[6], slot, used; float x, y; } spot[BLE_MAX + N_AP];
static struct { uint8_t act; long at; } hist[N_LOG];      /* newest first */
static int n_hist;

typedef struct {
    wifi_ap_info_t i;
    uint8_t id[6];
} ap_t;
static ap_t ap[N_AP], ap_open;     /* ap_open: the one whose file is open */
static int n_ap, ap_scanning, ap_seen, ap_missed, wifi_asked;
static long ap_at;

static struct {
    uint8_t addr[6], used, act, want, told, stayed;
    long want_at, flash_at, spoke_at, sang_at, visited;
    unsigned seen;
    char who[40];
} track[BLE_MAX];
static prof_event_t event[N_EVENTS];                      /* newest first */
static int n_event;
static uint8_t pulse[N_PULSE], pulse_used[N_PULSE];       /* newest last */
static int n_pulse;
static long news_at, pulse_at, began_at;

static struct { uint8_t addr[6], used; long at; } fly[N_FLY];
static int fly_at, sing, hops;
static long key_at, hop_at, glide_at;
static float frame_x, frame_y;

int profui_open(long now_ms)
{
    if (on)
        return 0;
    if (blehw_start() != 0)
        return -1;
    blescan_init(&scan);
    memset(spot, 0, sizeof spot);
    on = 1;
    target = cursor = sound = n_hist = 0;
    sel_kind = ON_PLACE;
    n_ap = ap_scanning = ap_seen = wifi_asked = n_event = n_pulse = 0;
    ap_at = 0;
    began_at = news_at = pulse_at = key_at = hop_at = now_ms;
    glide_at = 0;
    fly_at = sing = hops = 0;
    memset(fly, 0, sizeof fly);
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
    chime_stop();
    blehw_stop();
    blescan_init(&scan);           /* nothing about others is kept */
    memset(&prey, 0, sizeof prey);
    memset(spot, 0, sizeof spot);
    memset(sel, 0, sizeof sel);
    memset(hist, 0, sizeof hist);
    memset(ap, 0, sizeof ap);
    memset(&ap_open, 0, sizeof ap_open);
    memset(track, 0, sizeof track);
    memset(event, 0, sizeof event);
    memset(fly, 0, sizeof fly);
    sing = 0;
    on = target = n_hist = n_event = n_pulse = n_ap = 0;
}

int profui_on(void)
{
    return on;
}

static int total(void)
{
    return 1 + scan.n + n_ap;
}

static int kind_at(int c)
{
    return c <= 0 ? ON_PLACE : c <= scan.n ? ON_BLE : ON_AP;
}

static int ap_find(const uint8_t *id)
{
    for (int i = 0; i < n_ap; i++)
        if (memcmp(ap[i].id, id, 6) == 0)
            return i;
    return -1;
}

static void keep_sel(void)
{
    sel_kind = kind_at(cursor);
    if (sel_kind == ON_BLE)
        memcpy(sel, scan.d[cursor - 1].addr, 6);
    else if (sel_kind == ON_AP)
        memcpy(sel, ap[cursor - 1 - scan.n].id, 6);
}

static void place_cursor(void)
{
    if (sel_kind != ON_PLACE) {
        int i = sel_kind == ON_BLE ? blescan_find(&scan, sel) : ap_find(sel);
        if (i >= 0)
            cursor = 1 + i + (sel_kind == ON_AP ? scan.n : 0);
        else
            cursor = 0;                          /* it left: back to this place */
    }
    keep_sel();
}

static int silent(void)
{
    return now - prey.last_ms > SILENT_MS;
}

static void clicks(void)
{
    blegeiger_set(ble_dbm(&prey), target && file == ON_BLE && !silent() && !lost[0]);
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

static int track_of(const uint8_t *addr)
{
    for (int i = 0; i < BLE_MAX; i++)
        if (track[i].used && memcmp(track[i].addr, addr, 6) == 0)
            return i;
    return -1;
}

static unsigned hash(const uint8_t *addr)
{
    unsigned h = 2166136261u;
    for (int i = 0; i < 6; i++)
        h = (h ^ addr[i]) * 16777619u;
    return h ^ h >> 15;
}

static float side(const uint8_t *addr)           /* as on the map */
{
    for (int i = 0; i < BLE_MAX + N_AP; i++)
        if (spot[i].used && memcmp(spot[i].addr, addr, 6) == 0)
            return cosf((float)spot[i].slot * 6.2831853f / SLOTS) * 0.8f;
    return 0;
}

/* Up: it came. Down: it left. Three: it does something else now. */
static void jingle(const uint8_t *addr, int a, int b, int c)
{
    int n = (int)(hash(addr) % CHIME_NOTES);
    chime_play(n + a, 0.7f, 0, 0);
    chime_play(n + b, 0.7f, 0, 110);
    if (c)
        chime_play(n + c, 0.7f, 0, 220);
}

/* Every message heard since the last look: it flies to the V1, and is a note. */
static void messages(void)
{
    for (int k = 0; k < scan.n; k++) {
        const ble_dev_t *d = &scan.d[k];
        int i = track_of(d->addr);
        if (i < 0 || track[i].seen == d->seen)
            continue;
        track[i].seen = d->seen;
        track[i].spoke_at = now;
        memcpy(fly[fly_at].addr, d->addr, 6);
        fly[fly_at].at = now;
        fly[fly_at].used = 1;
        fly_at = (fly_at + 1) % N_FLY;
        if (now - track[i].sang_at >= SING_MS) {
            float p = (float)ble_percent(ble_dbm(d)) / 100.0f;
            track[i].sang_at = now;
            chime_play((int)(hash(d->addr) % CHIME_NOTES), 0.04f + 0.5f * p * p, side(d->addr), 0);
        }
    }
}

static void tell(const char *what, const char *who)
{
    memmove(event + 1, event, sizeof event - sizeof event[0]);
    event[0].at = now;
    snprintf(event[0].text, sizeof event[0].text, "%s: %s", what, who);
    if (n_event < N_EVENTS)
        n_event++;
}

/* Once a second: what is different. A device that changes its address is one
 * that left and a new one; nothing here tries to see through that. */
static void news(void)
{
    int warm = now - began_at < WARM_MS;
    for (int i = 0; i < BLE_MAX; i++) {
        if (!track[i].used || blescan_find(&scan, track[i].addr) >= 0)
            continue;
        if (track[i].told) {
            tell("Gone", track[i].who);
            jingle(track[i].addr, 2, 0, 0);
        }
        track[i].used = 0;
    }
    for (int k = 0; k < scan.n; k++) {
        const ble_dev_t *d = &scan.d[k];
        int at = -1, room = -1;
        for (int i = 0; i < BLE_MAX && at < 0; i++) {
            if (track[i].used && memcmp(track[i].addr, d->addr, 6) == 0)
                at = i;
            else if (!track[i].used && room < 0)
                room = i;
        }
        if (at < 0) {
            if (room < 0)
                continue;
            at = room;
            memset(&track[at], 0, sizeof track[at]);
            memcpy(track[at].addr, d->addr, 6);
            track[at].used = 1;
            track[at].act = track[at].want = d->act;
            track[at].flash_at = now - FLASH_MS;
            track[at].seen = d->seen;
        }
        ble_label(d, track[at].who, sizeof track[at].who);
        if (!track[at].told && d->seen >= 3 && ble_dbm(d) >= NEWS_DBM) {
            track[at].told = 1;
            if (!warm) {
                tell("New", track[at].who);
                jingle(d->addr, 0, 2, 0);
                track[at].flash_at = now;
            }
        }
        if (d->act != track[at].want) {
            track[at].want = d->act;
            track[at].want_at = now;
        } else if (track[at].act != track[at].want && now - track[at].want_at >= SETTLE_MS) {
            int first = !track[at].act;          /* it had not spoken yet */
            track[at].act = track[at].want;
            if (!first && ble_act_known(d->act)) {
                tell(ble_act_text(d->act), track[at].who);
                jingle(d->addr, 0, 2, 4);
                track[at].flash_at = now;
            }
        }
        if (!track[at].stayed && ble_is_tag(d->kind) && d->away && now - d->first_ms >= STAY_MS) {
            track[at].stayed = 1;
            tell("Here for 10 min", track[at].who);
            track[at].flash_at = now;
        }
    }
}

static int in_use(void)
{
    int n = 0;
    for (int i = 0; i < scan.n; i++)
        n += ble_in_use(scan.d[i].act);
    return n;
}

static void beat(void)
{
    memmove(pulse, pulse + 1, N_PULSE - 1);
    memmove(pulse_used, pulse_used + 1, N_PULSE - 1);
    pulse[N_PULSE - 1] = (uint8_t)scan.n;
    pulse_used[N_PULSE - 1] = (uint8_t)in_use();
    if (n_pulse < N_PULSE)
        n_pulse++;
}

/* The networks. 1 when there is a new list. Turns Wi-Fi on; afterwards it goes
 * off by itself like after any other screen that uses it (wifi_save_tick()). */
static int networks(void)
{
    if (waking || lost[0])
        return 0;                                /* Bluetooth first */
    if (!wifi_asked) {
        wifi_asked = 1;
        wifi_listen();
    }
    if (!wifi_radio_on()) {
        int had = n_ap;
        n_ap = ap_scanning = ap_seen = 0;
        return had > 0;
    }
    if (!ap_scanning && (!ap_at || now - ap_at >= (!n_ap || (target && file == ON_AP) ? AP_SCAN_OPEN_MS : AP_SCAN_MS))) {
        ap_at = now;
        ap_scanning = 1;
        wifi_trigger_scan();
    }
    if (!wifi_tick(now) || !ap_scanning)
        return 0;
    ap_scanning = 0;
    ap_seen = 1;
    n_ap = 0;
    for (int i = 0; i < wifi_ap_count() && n_ap < N_AP; i++) {
        unsigned m[6];
        if (wifi_get_ap(i, &ap[n_ap].i) != 0 ||
            sscanf(ap[n_ap].i.bssid, "%x:%x:%x:%x:%x:%x", m, m + 1, m + 2, m + 3, m + 4, m + 5) != 6)
            continue;
        for (int k = 0; k < 6; k++)
            ap[n_ap].id[k] = (uint8_t)m[5 - k];
        n_ap++;
    }
    if (target && file == ON_AP) {
        int i = ap_find(ap_open.id);
        ap_missed = i >= 0 ? 0 : ap_missed + 1;
        if (i >= 0)
            ap_open = ap[i];
        else if (ap_missed > 1)                  /* one scan can miss a weak one */
            ap_open.i.rssi = 0;
    }
    return 1;
}

int profui_action(action_t a, long now_ms)
{
    now = key_at = now_ms;
    if (target) {
        if (a == ACT_PLAYPAUSE && file == ON_BLE) {
            sound = !sound;
            blegeiger_stop();
            chime_stop();                        /* one of them has the jack */
            if (sound && blegeiger_start() != 0)
                sound = 0;
            if (!sound && sing)
                sing = chime_start() == 0;
            clicks();
        } else if (a == ACT_PLAYPAUSE && file == ON_PLACE) {
            sing = !sing;
            if (!sing)
                chime_stop();
            else if (chime_start() != 0)
                sing = 0;
        } else if (a == ACT_BACK) {
            blegeiger_stop();
            if (sing)
                sing = chime_start() == 0;
            sound = target = 0;
            place_cursor();
            glitch_at = now;
        }
        return 0;
    }
    if (a == ACT_BACK) {
        profui_close();
        return 1;
    }
    if (a == ACT_NEXT || a == ACT_PREV) {
        cursor = (cursor + (a == ACT_NEXT ? 1 : total() - 1)) % total();
        keep_sel();
        keep_until = now + HOLD_MS;
        glitch_at = now;
    } else if (a == ACT_PLAYPAUSE && (scan.n || n_ap)) {
        file = kind_at(cursor);
        target = 1;
        n_hist = 0;
        glitch_at = opened_at = now;
        if (file == ON_BLE) {
            prey = scan.d[cursor - 1];
            log_state();
        } else if (file == ON_AP) {
            ap_open = ap[cursor - 1 - scan.n];
            ap_missed = 0;
        }
    }
    return 0;
}

static int alone(void)
{
    return !target && !waking && !lost[0] && now - key_at >= IDLE_MS;
}

/* Nobody presses a key: the frame goes to who has news, else to the one it has
 * not been at for longest, those with something to say first. */
static void hunt(void)
{
    int pick = -1;
    long best = 0;
    if (!alone() || now - hop_at < 1500)
        return;
    for (int k = 0; k < scan.n && pick < 0; k++) {
        int i = track_of(scan.d[k].addr);
        if (i >= 0 && now - track[i].flash_at < FLASH_MS && track[i].visited < track[i].flash_at)
            pick = k;
    }
    if (pick < 0) {
        if (now - hop_at < STAY_ON_MS)
            return;
        if (n_ap && hops % 5 == 4)
            pick = scan.n + hops / 5 % n_ap;
        for (int k = 0; k < scan.n && !(n_ap && hops % 5 == 4); k++) {
            int i = track_of(scan.d[k].addr);
            long v = i < 0 ? now : track[i].visited - (scan.d[k].act > 1 || scan.d[k].away ? 20000 : 0);
            if (pick < 0 || v < best) {
                pick = k;
                best = v;
            }
        }
    }
    if (pick < 0)
        return;
    cursor = pick + 1;
    keep_sel();
    hops++;
    hop_at = glitch_at = now;
    if (pick < scan.n) {
        int i = track_of(scan.d[pick].addr);
        if (i >= 0)
            track[i].visited = now;
    }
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
    messages();
    int changed = scan.n > 0;                    /* the map moves */
    if (waking != blehw_starting()) {
        waking = blehw_starting();
        changed = 1;
    }
    if (target && file == ON_BLE) {
        int i = blescan_find(&scan, prey.addr);
        if (i >= 0)
            prey = scan.d[i];
        log_state();
        clicks();
    }
    if (now - sort_at >= SORT_MS && now >= keep_until) {
        sort_at = now;
        blescan_expire(&scan, now, target && file == ON_BLE ? prey.addr : NULL);
        blescan_sort(&scan);
        place_cursor();
        changed = 1;
    }
    if (networks()) {
        place_cursor();
        changed = 1;
    }
    if (now - news_at >= 1000) {
        news_at = now;
        news();
        changed = 1;
    }
    if (now - pulse_at >= PULSE_MS) {
        pulse_at = now;
        beat();
    }
    hunt();
    return changed;
}

int profui_wait_ms(void)
{
    return moving() || !target || sing ? FRAME_MS : 150;
}

int profui_singing(void)
{
    return sing;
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
 * farthest from the others. It starts at the V1 and moves out. */
static int spot_of(const uint8_t *addr)
{
    unsigned taken = 0;
    int room = 0;
    for (int i = BLE_MAX + N_AP - 1; i >= 0; i--) {
        if (spot[i].used && memcmp(spot[i].addr, addr, 6) == 0)
            return i;
        if (spot[i].used)
            taken |= 1u << spot[i].slot;
        else
            room = i;
    }
    int s = 0, best = -1;
    for (int i = 0; i < SLOTS; i++) {
        int c = (addr[0] + i) % SLOTS, gap = 0;       /* a different start for each */
        while (gap < SLOTS / 2 && !(taken >> ((c + gap) % SLOTS) & 1) &&
               !(taken >> ((c + SLOTS - gap) % SLOTS) & 1))
            gap++;
        if (gap > best) {
            best = gap;
            s = c;
        }
    }
    memcpy(spot[room].addr, addr, 6);
    spot[room].slot = (uint8_t)s;
    spot[room].used = 1;
    spot[room].x = CX;
    spot[room].y = CY;
    return room;
}

/* Once a frame: everything goes part of the way to where it belongs. */
static void glide(void)
{
    long dt = now - glide_at;
    int far = !glide_at || dt > 600;
    float k = far ? 1.0f : 1.0f - expf(-(float)dt / 160.0f), kf = far ? 1.0f : 1.0f - expf(-(float)dt / 70.0f);
    float fx = CX, fy = CY;
    glide_at = now;
    for (int i = 0; i < BLE_MAX + N_AP; i++)
        if (spot[i].used && blescan_find(&scan, spot[i].addr) < 0 && ap_find(spot[i].addr) < 0)
            spot[i].used = 0;
    for (int i = 1; i < total(); i++) {
        int b = i <= scan.n;
        int dbm = b ? ble_dbm(&scan.d[i - 1]) : ap[i - 1 - scan.n].i.rssi;
        int at = spot_of(b ? scan.d[i - 1].addr : ap[i - 1 - scan.n].id);
        float a = (float)spot[at].slot * 6.2831853f / SLOTS, r = 26.0f + (float)(100 - ble_percent(dbm)) * 0.52f;
        spot[at].x += (CX + cosf(a) * r * 1.25f - spot[at].x) * k;
        spot[at].y += (CY + sinf(a) * r - spot[at].y) * k;
        if (i == cursor) {
            fx = spot[at].x;
            fy = spot[at].y;
        }
    }
    frame_x += (fx - frame_x) * kf;
    frame_y += (fy - frame_y) * kf;
}

static void where(const uint8_t *addr, int *x, int *y)
{
    int i = spot_of(addr);
    *x = (int)(spot[i].x + 0.5f);
    *y = (int)(spot[i].y + 0.5f);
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

/* Built from parts, so that every one looks like something. Half rows: bit 4 is
 * the left edge, bit 0 the middle. */
void prof_creature(const uint8_t *addr, int tag, int mood, int step, uint16_t *row)
{
    static const uint8_t ears[8][2] = {
        { 0x08, 0x04 }, { 0x04, 0x04 }, { 0x0c, 0x0e }, { 0x10, 0x08 }, { 0x00, 0x07 }, { 0x01, 0x01 }, { 0x18, 0x0c }, { 0x05, 0x07 } };
    static const uint8_t body[8][4] = {
        { 0x07, 0x0f, 0x1f, 0x0f }, { 0x0f, 0x0f, 0x0f, 0x0f }, { 0x0f, 0x1f, 0x1f, 0x1f }, { 0x07, 0x0f, 0x0f, 0x07 },
        { 0x07, 0x1f, 0x17, 0x07 }, { 0x0f, 0x0f, 0x1f, 0x17 }, { 0x07, 0x0f, 0x1f, 0x1f }, { 0x0f, 0x1f, 0x0f, 0x07 } };
    static const uint8_t legs[6][2][2] = {
        { { 0x04, 0x08 }, { 0x04, 0x04 } }, { { 0x0a, 0x10 }, { 0x0a, 0x08 } }, { { 0x08, 0x0c }, { 0x04, 0x0c } },
        { { 0x0d, 0x09 }, { 0x0d, 0x05 } }, { { 0x15, 0x00 }, { 0x0a, 0x00 } }, { { 0x06, 0x0c }, { 0x06, 0x06 } } };
    unsigned h = hash(addr);
    uint8_t half[CRIT_H];
    const uint8_t *e = ears[h & 7], *b = body[h >> 3 & 7], *l = legs[(h >> 6) % 6][step & 1];
    half[0] = e[0];
    half[1] = e[1];
    memcpy(half + 2, b, 4);
    half[6] = l[0];
    half[7] = l[1];
    if (mood != CRIT_ASLEEP)
        half[3] &= (uint8_t)~(tag ? 0x01 : 0x04);
    else
        half[4] &= (uint8_t)~(tag ? 0x03 : 0x04);    /* the eyes are lower: shut */
    if (mood == CRIT_TALKS)
        half[5] &= (uint8_t)~0x03;
    for (int y = 0; y < CRIT_H; y++) {
        row[y] = (uint16_t)(half[y] << 4);
        for (int k = 1; k < 5; k++)
            row[y] |= (uint16_t)((half[y] >> k & 1) << (4 - k));
    }
}

/* Its creature with the feet at y + 4 (scale 1). Red: in use, or a tag without
 * its owner. Pale: says nothing about itself. It jumps when it was heard. */
static void creature(int x, int y, const ble_dev_t *d, int scale, uint32_t c, uint32_t back)
{
    uint16_t row[CRIT_H];
    int i = track_of(d->addr);
    long t = i >= 0 ? now - track[i].spoke_at : HOP_UP_MS;
    int up = i >= 0 && track[i].spoke_at && t < HOP_UP_MS, awake = lone(d) || ble_in_use(d->act);
    if (!awake && brief(d) && !(d->act && ble_act_known(d->act)))
        awake = (now + (long)(hash(d->addr) & 0xfff)) % 3200 > 160;          /* it blinks */
    prof_creature(d->addr, ble_is_tag(d->kind) || d->kind == BLE_FINDMY,
                  up ? CRIT_TALKS : awake ? CRIT_AWAKE : CRIT_ASLEEP, up, row);
    x -= CRIT_W * scale / 2;
    y -= CRIT_H * scale / 2 + (up ? scale == 1 ? 2 : scale : 0);
    if (scale == 1)
        gfx_rect(x - 1, y - 1, CRIT_W + 2, CRIT_H + 2, back);
    for (int r = 0; r < CRIT_H; r++)
        for (int k = 0; k < CRIT_W; k++)
            if (row[r] >> (CRIT_W - 1 - k) & 1)
                gfx_rect(x + k * scale, y + r * scale, scale, scale, c);
}

/* Cuts a text to the letters typed so far. */
static void typed(char *s, int *room)
{
    char *p = s;
    while (*p && *room > 0) {
        p++;
        while ((*p & 0xc0) == 0x80)
            p++;
        (*room)--;
    }
    *p = '\0';
}

/* Something just happened to it. */
static void flash(const uint8_t *addr, int x, int y)
{
    for (int i = 0; i < BLE_MAX; i++)
        if (track[i].used && now - track[i].flash_at < FLASH_MS && memcmp(track[i].addr, addr, 6) == 0) {
            int r = 8 + (int)((now - track[i].flash_at) / 150 % 5) * 2;
            ui_outline(x - r, y - r, 2 * r + 1, 2 * r + 1, C_ACCENT);
        }
}

static const char *ap_name(const ap_t *a)
{
    return a->i.ssid[0] ? a->i.ssid : "Hidden network";
}

static int ap_open_net(const ap_t *a)
{
    return strcmp(a->i.sec, "OPEN") == 0;
}

static void draw_panel(void)
{
    char name[48], near[64], right[24];
    char l2[64];
    int room = now - glitch_at < 3000 ? (int)((now - glitch_at) / TYPE_MS) : 999, wide = 216;
    int hot = 0, kind = kind_at(cursor);
    if (kind == ON_PLACE) {
        snprintf(name, sizeof name, "This place");
        if (ap_seen)
            snprintf(right, sizeof right, "%d Wi-Fi", wifi_ap_count());
        else
            right[0] = '\0';
        snprintf(l2, sizeof l2, "%s", n_event ? event[0].text : "Nothing has changed yet");
        hot = n_event && now - event[0].at < 10000;
        snprintf(near, sizeof near, "%d signal%s, %d in use", scan.n, scan.n == 1 ? "" : "s", in_use());
    } else if (kind == ON_BLE) {
        const ble_dev_t *d = &scan.d[cursor - 1];
        ble_label(d, name, sizeof name);
        snprintf(right, sizeof right, "%d dBm", ble_dbm(d));
        snprintf(l2, sizeof l2, "%s", brief(d) ? brief(d) : "Says nothing about itself");
        hot = lone(d) || ble_in_use(d->act);
        char t[16];
        ago(t, sizeof t, now - d->first_ms);
        snprintf(near, sizeof near, "%s, for %s", ble_near_text(ble_dbm(d)), t);
        wide = 168;
    } else {
        const ap_t *a = &ap[cursor - 1 - scan.n];
        snprintf(name, sizeof name, "%s", ap_name(a));
        snprintf(right, sizeof right, "%d dBm", a->i.rssi);
        snprintf(l2, sizeof l2, "Wi-Fi, %s", ap_open_net(a) ? "no password" : a->i.sec);
        hot = ap_open_net(a);
        snprintf(near, sizeof near, "%s. Channel %d", ble_near_text(a->i.rssi), a->i.channel);
    }
    ui_focus_bar(0, 231, 240, PART_END - 231);
    if (kind == ON_BLE)
        creature(208, 275, &scan.d[cursor - 1], 4, hot ? C_ON_ACC : C_ON, 0);
    typed(name, &room);
    typed(l2, &room);
    typed(near, &room);
    text_mid_right(&font_g9, 228, 234, 20, right, C_ON);
    text_mid_bold(&font_g11, 12, 234, 20, name, C_ON, 208 - gfx_text_width(&font_g9, right));
    text_mid(&font_g9, 12, 254, 18, l2, hot ? C_ON_ACC : C_ON_SOFT, wide);
    text_mid(&font_g9, 12, 272, 18, near, C_ON_SOFT, wide);
}

static void draw_map(void)
{
    char s[64];
    int used = in_use();
    draw_header("PROFILER");
    if (lost[0] || (!scan.n && !n_ap)) {
        draw_info(lost[0] ? lost : "NOTHING HEARD YET", lost[0] ? C_GOLD : C_MUTED, "", C_DIM);
        draw_none(PART_TOP, lost[0] ? "The radio stopped" : blehw_starting() ? "Starting Bluetooth…" : "Listening…",
                  lost[0] ? "Go back and open it again" : blehw_starting() ? "The first time takes 10 seconds" :
                  "It only listens, it never connects");
        draw_help("");
        return;
    }
    snprintf(s, sizeof s, "%d IN USE", used);
    draw_info(alone() ? "LOOKING AROUND BY ITSELF" : "MIDDLE = NEAR, DIRECTION UNKNOWN", C_MUTED, s, used ? C_GOLD : C_DIM);
    glide();
    int px = CX, py = CY;
    for (int i = total() - 1; i > 0; i--) {
        int b = i <= scan.n, x, y;
        const ble_dev_t *d = b ? &scan.d[i - 1] : NULL;
        const ap_t *a = b ? NULL : &ap[i - 1 - scan.n];
        int live = b && ble_in_use(d->act);
        where(b ? d->addr : a->id, &x, &y);
        if (i == cursor) {
            px = x;
            py = y;
        } else {
            wire(CX, CY, x, y, live ? C_GOLD : C_BORDER, b ? 4 : 8, 0);
        }
    }
    if (cursor)
        wire(px, py, CX, CY, C_FG, 1, 0);
    for (int i = 0; i < N_FLY; i++) {            /* the messages */
        long t = now - fly[i].at;
        int k = fly[i].used && t < FLY_MS ? blescan_find(&scan, fly[i].addr) : -1;
        if (k < 0)
            continue;
        int x, y;
        uint32_t c = colour(&scan.d[k]);
        where(fly[i].addr, &x, &y);
        for (int tail = 0; tail < 3; tail++) {
            long at = t - tail * 35;
            if (at >= 0)
                gfx_rect(x + (int)((CX - x) * at / FLY_MS) - !tail, y + (int)((CY - y) * at / FLY_MS) - !tail,
                         tail ? 2 : 3, tail ? 2 : 3, c);
        }
    }
    for (int i = total() - 1; i > 0; i--) {
        int x, y, r = 3;
        if (i <= scan.n) {
            const ble_dev_t *d = &scan.d[i - 1];
            where(d->addr, &x, &y);
            creature(x, y, d, 1, brief(d) ? colour(d) : C_DIM, C_BG);
            flash(d->addr, x, y);
        } else {                                 /* a network: a ring */
            const ap_t *a = &ap[i - 1 - scan.n];
            where(a->id, &x, &y);
            gfx_circle(x, y, r + 3, C_BG);
            gfx_circle(x, y, r + 2, ap_open_net(a) ? C_GOLD : C_FG);
            gfx_circle(x, y, r, C_BG);
            gfx_circle(x, y, 1, ap_open_net(a) ? C_GOLD : C_FG);
        }
    }
    gfx_rect(CX - 11, CY - 8, 23, 17, C_FG);
    text_mid(&font_g9, CX - 6, CY - 8, 17, "V1", C_INK_DARK, 0);
    long t = now - glitch_at;
    corners((int)(frame_x + 0.5f), (int)(frame_y + 0.5f), (cursor ? 9 : 15) + (t >= 0 && t < GLITCH_MS ? (int)(GLITCH_MS - t) / 20 : 0), C_ACCENT);
    draw_panel();
    draw_help(cursor ? "PLAY: OPEN ITS FILE" : "PLAY: WHAT HAPPENED, SOUND");
}

/* How busy it has been, and what changed. */
static void draw_place(void)
{
    char s[64];
    int used = in_use(), y = 62, h = 52, most = 8;
    draw_header("THIS PLACE");
    snprintf(s, sizeof s, "%d SIGNAL%s, %d IN USE", scan.n, scan.n == 1 ? "" : "S", used);
    draw_info(lost[0] ? lost : s, lost[0] || used ? C_GOLD : C_MUTED, "LAST 18 MIN", C_DIM);
    for (int i = 0; i < N_PULSE; i++)
        most = pulse[i] > most ? pulse[i] : most;
    gfx_rect(12, y, 216, h, C_WELL);
    for (int i = 1; i < 4; i++)
        gfx_rect(12, y + h * i / 4, 216, 1, C_GRID);
    for (int i = N_PULSE - n_pulse; i < N_PULSE; i++) {
        int all = pulse[i] * (h - 4) / most, u = pulse_used[i] * (h - 4) / most;
        gfx_rect(12 + i * 2, y + h - all, 2, all, C_TRACK);
        if (all)
            gfx_rect(12 + i * 2, y + h - all, 2, 2, C_FG);
        if (u || pulse_used[i])
            gfx_rect(12 + i * 2, y + h - (u > 2 ? u : 2), 2, u > 2 ? u : 2, C_GOLD);
    }
    draw_head(118, "WHAT CHANGED");
    y = 118 + HEAD_H;
    if (!n_event)
        text_mid(&font_g9, 12, y, FACT_H, now - began_at < WARM_MS ? "Getting to know who is here…" : "Nothing yet",
                 C_MUTED, 216);
    for (int i = 0; i < n_event && y + FACT_H <= PART_END; i++, y += FACT_H) {
        ago(s, sizeof s, now - event[i].at);
        int fresh = now - event[i].at < 10000;
        text_mid_right(&font_g9, 228, y, FACT_H - 1, s, C_MUTED);
        text_mid(&font_g9, 12, y, FACT_H - 1, event[i].text, fresh ? C_GOLD : C_FG, 208 - gfx_text_width(&font_g9, s));
        gfx_rect(12, y + FACT_H - 1, 216, 1, C_HAIR);
    }
    draw_help(sing ? "PLAY: SOUND OFF" : "PLAY: HEAR THEM ALL");
}

/* The name, big words, how strong, and the facts. */
static int draw_file(const char *name, const char *big, uint32_t c, int pct, prof_row_t *r, int n)
{
    int y = 124, shown = (int)((now - opened_at) / ROW_MS);
    text_mid_bold(&font_g11, 12, 60, 20, name, C_FG, 216);
    int fits = gfx_text_width(&font_g11b, big) * 2 <= 212;
    glitch(12, fits ? 105 : 100, big, c, fits ? 2 : 1);
    for (int i = 0; i < 36; i++)
        gfx_rect(12 + i * 6, 113, 4, 7, i * 100 < pct * 36 ? c : C_TRACK);
    for (int i = 0; i < n && i < shown && y + FACT_H <= PART_END; i++, y += FACT_H)
        draw_fact(y, r[i].what, r[i].val, C_FG);
    return shown > n ? y : PART_END;
}

static void draw_network(void)
{
    char s[64], link[40];
    prof_row_t r[PROF_ROWS];
    int n = 0, same = 0, heard = ap_open.i.rssi != 0;
    draw_header("TARGET");
    snprintf(s, sizeof s, "%d dBm", ap_open.i.rssi);
    draw_info("WI-FI NETWORK", C_MUTED, heard ? s : "NO SIGNAL", C_DIM);
    for (int i = 0; i < wifi_ap_count(); i++) {
        wifi_ap_info_t o;
        same += wifi_get_ap(i, &o) == 0 && o.channel == ap_open.i.channel && strcmp(o.bssid, ap_open.i.bssid) != 0;
    }
    n = add(r, n, "Lock", ap_open_net(&ap_open) ? "None, open network" : ap_open.i.sec);
    snprintf(s, sizeof s, "%d, %s GHz", ap_open.i.channel, ap_open.i.freq >= 5000 ? "5" : "2.4");
    n = add(r, n, "Channel", s);
    snprintf(s, sizeof s, "%d other%s", same, same == 1 ? "" : "s");
    n = add(r, n, "On this channel", same ? s : "Only this one");
    wifi_link_label(link, sizeof link);
    if (ap_open.i.ssid[0] && strcmp(link, ap_open.i.ssid) == 0)
        n = add(r, n, "This V1", "Is on it");
    draw_file(ap_name(&ap_open), heard ? ble_near_text(ap_open.i.rssi) : "Gone quiet",
              !heard ? C_DIM : ap_open_net(&ap_open) ? C_GOLD : C_FG, heard ? ble_percent(ap_open.i.rssi) : 0, r, n);
    draw_help("");
}

static void draw_target(void)
{
    char s[64], name[48], t[16];
    prof_row_t r[PROF_ROWS];
    int quiet = silent(), dbm = ble_dbm(&prey);
    draw_header("TARGET");
    snprintf(s, sizeof s, "%d dBm", dbm);
    draw_info(sound ? "CLICKS ON" : "CLICKS OFF", C_MUTED, quiet ? "NO SIGNAL" : s, C_DIM);
    ble_label(&prey, name, sizeof name);
    creature(212, 74, &prey, 3, quiet ? C_DIM : colour(&prey), C_BG);
    int y = draw_file(name, lost[0] ? "Offline" : quiet ? "Gone quiet" : prey.act > 1 ? ble_act_text(prey.act) :
                      ble_near_text(dbm), quiet ? C_DIM : colour(&prey), quiet ? 0 : ble_percent(dbm),
                      r, prof_rows(&prey, now, r));
    if (n_hist > 1 && y + HEAD_H + FACT_H <= PART_END) {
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
    if (!target)
        draw_map();
    else if (file == ON_BLE)
        draw_target();
    else if (file == ON_AP)
        draw_network();
    else
        draw_place();
}

const char *profui_screen_name(void)
{
    return !target ? "profiler" : file == ON_BLE ? "profiler:target" : file == ON_AP ? "profiler:network" : "profiler:place";
}

const char *profui_cursor_name(void)
{
    static char s[48];
    int k = target ? file : kind_at(cursor);
    if (k == ON_PLACE)
        snprintf(s, sizeof s, "This place");
    else if (k == ON_AP)
        snprintf(s, sizeof s, "%s", ap_name(target ? &ap_open : &ap[cursor - 1 - scan.n]));
    else
        ble_label(target ? &prey : &scan.d[cursor - 1], s, sizeof s);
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

int profui_events(const prof_event_t **e)
{
    *e = event;
    return n_event;
}
