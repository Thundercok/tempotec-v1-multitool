#include "room_ui.h"

#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cast.h"
#include "gfx.h"
#include "netdiag.h"
#include "settings.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define VIS ((PART_END - PART_TOP) / PART_ROW2)
#define FIRST_WAIT_MS 10000L         /* a TV may take this long to fetch the sound */
#define LOST_MS 3000L                /* the stream ends at a new sample rate: throw again after this */
#define MAX_TRIES 3
#define WAKE_WAIT_S 90
#define VOL_STEP 5

/* ---- One job at a time, on its own thread ---- */

typedef enum { J_NONE, J_FIND, J_THROW, J_STOP, J_VOL, J_LOOK, J_WAKE } job_t;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
/* under mu: */
static job_t job;
static int news;                      /* something to draw */
static room_renderer_t tv[ROOM_MAX_RENDERERS];
static int ntv, looked;
static room_wol_target_t pc[ROOM_MAX_TARGETS];
static int npc, nsaved;               /* pc[]: the saved ones first */
static int throw_rc;                  /* the last J_THROW: 0 it took it */
static int waking = -1, wake_stop, wake_end;     /* pc[waking]; wake_end 1: awake, -1: gave up */

/* what the thread works on: written before it starts */
static room_renderer_t job_tv;
static char job_url[160], job_title[48];
static int job_vol;
static uint8_t job_mac[6];
static char job_ip[20];

static struct { char host[32], path[96], iface[16]; unsigned short port; } fake;

static const char *iface(void) { return fake.iface[0] ? fake.iface : CAST_IFACE; }

/* The address every computer of this Wi-Fi hears. */
static void broadcast_ip(char *out, size_t cap)
{
    struct ifaddrs *l, *i;
    out[0] = '\0';
    if (getifaddrs(&l) != 0)
        return;
    for (i = l; i; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && i->ifa_netmask && strcmp(i->ifa_name, iface()) == 0) {
            struct in_addr a = ((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr;
            a.s_addr |= ~((struct sockaddr_in *)(void *)i->ifa_netmask)->sin_addr.s_addr;
            inet_ntop(AF_INET, &a, out, (socklen_t)cap);
            break;
        }
    freeifaddrs(l);
}

static void do_wake(void)
{
    char all[20];
    room_wol_target_t t;
    broadcast_ip(all, sizeof all);
    memset(&t, 0, sizeof t);
    snprintf(t.ip, sizeof t.ip, "%s", job_ip);
    int end = -1;
    for (int s = 0; s < WAKE_WAIT_S; s += 3) {
        if (s < 9) {                  /* three times: a packet can get lost */
            (void)room_send_wol(job_mac, NULL, 9);
            if (all[0])
                (void)room_send_wol(job_mac, all, 9);
        }
        if (t.ip[0] && room_check_target_awake(&t, 0, 300) == 1) {
            end = 1;
            break;
        }
        for (int k = 0; k < 20; k++) {
            pthread_mutex_lock(&mu);
            int stop = wake_stop;
            pthread_mutex_unlock(&mu);
            if (stop || (!t.ip[0] && s >= 6)) {
                s = WAKE_WAIT_S;
                break;
            }
            usleep(100000);
        }
    }
    pthread_mutex_lock(&mu);
    wake_end = end;
    if (waking >= 0 && waking < npc)
        pc[waking].awake = end == 1;
    pthread_mutex_unlock(&mu);
}

static void *work(void *arg)
{
    job_t j = *(job_t *)arg;
    free(arg);
    if (j == J_FIND) {
        static room_renderer_t got[ROOM_MAX_RENDERERS];
        int n = fake.host[0] ? room_probe_upnp_url(fake.host, fake.port, fake.path, 1, 1000, &got[0]) == 0
                             : room_discover_upnp(got, ROOM_MAX_RENDERERS, 3000);
        int k = 0;
        for (int i = 0; i < n; i++)    /* a volume alone plays nothing */
            if (got[i].has_avt)
                got[k++] = got[i];
        pthread_mutex_lock(&mu);
        memcpy(tv, got, sizeof tv);
        ntv = k;
        looked = 1;
        pthread_mutex_unlock(&mu);
    } else if (j == J_THROW) {
        int rc = room_throw_audio(&job_tv, job_url, job_title, 4000);
        int v = rc == 0 && job_tv.has_rc ? room_get_volume(&job_tv, 1500) : -1;
        pthread_mutex_lock(&mu);
        throw_rc = rc;
        job_tv.volume = v;
        pthread_mutex_unlock(&mu);
    } else if (j == J_STOP) {
        (void)room_stop(&job_tv, 1500);
    } else if (j == J_VOL) {
        room_renderer_t t = job_tv;
        (void)room_set_volume(&t, job_vol, 1500);
    } else if (j == J_LOOK) {
        for (int i = 0;; i++) {
            pthread_mutex_lock(&mu);
            room_wol_target_t t = pc[i < npc ? i : 0];
            int more = i < nsaved && !wake_stop;
            pthread_mutex_unlock(&mu);
            if (!more)
                break;
            int up = t.ip[0] ? room_check_target_awake(&t, 0, 250) : -1;
            pthread_mutex_lock(&mu);
            if (i < npc && memcmp(pc[i].mac, t.mac, 6) == 0)
                pc[i].awake = up;
            news = 1;
            pthread_mutex_unlock(&mu);
        }
    } else if (j == J_WAKE) {
        do_wake();
    }
    pthread_mutex_lock(&mu);
    job = J_NONE;
    news = 1;
    pthread_mutex_unlock(&mu);
    return NULL;
}

static job_t running(void)
{
    pthread_mutex_lock(&mu);
    job_t j = job;
    pthread_mutex_unlock(&mu);
    return j;
}

/* 0 when it has begun; -1 while another one runs. */
static int begin(job_t j)
{
    pthread_t th;
    job_t *a = malloc(sizeof *a);
    int rc = -1;
    if (!a)
        return -1;
    *a = j;
    pthread_mutex_lock(&mu);
    if (job == J_NONE) {
        job = j;
        wake_stop = 0;
        if (pthread_create(&th, NULL, work, a) == 0) {
            pthread_detach(th);
            rc = 0;
        } else {
            job = J_NONE;
        }
    }
    pthread_mutex_unlock(&mu);
    if (rc != 0)
        free(a);
    return rc;
}

/* ---- Throw to TV ---- */

static enum { T_OFF, T_GOING, T_ON } state;
static room_renderer_t on_tv;
static int own_cast;                  /* the listen link was off before */
static int cur, tries, want_stop, want_vol = -1;
static long lost_at, heard_at, wait_ms;
static char why[64], say[80];

const char *roomui_say(void)
{
    static char out[80];
    if (!say[0])
        return NULL;
    snprintf(out, sizeof out, "%s", say);
    say[0] = '\0';
    return out;
}

/* The link of the sound alone: ".../?k=KEY" to ".../live?k=KEY". */
static int live_url(char *out, size_t cap)
{
    char u[128];
    if (cast_link_iface(iface(), u, sizeof u) != 0)
        return -1;
    char *q = strstr(u, "/?");
    if (!q)
        return -1;
    snprintf(out, cap, "%.*s/live%s", (int)(q - u), u, q + 1);
    return 0;
}

static int send_throw(void)
{
    if (live_url(job_url, sizeof job_url) != 0) {
        snprintf(why, sizeof why, "The V1 has no Wi-Fi address");
        return -1;
    }
    snprintf(job_title, sizeof job_title, "Music from the V1");
    job_tv = on_tv;
    return begin(J_THROW);
}

static void ended(const char *msg)
{
    if (own_cast)
        (void)cast_set_enabled(0);
    own_cast = 0;
    state = T_OFF;
    want_vol = -1;
    if (msg) {
        if (msg != why)
            snprintf(why, sizeof why, "%s", msg);
        snprintf(say, sizeof say, "%.40s: %s", on_tv.name, msg);
    }
}

static void throw_to(const room_renderer_t *r)
{
    on_tv = *r;
    why[0] = '\0';
    tries = want_stop = 0;
    want_vol = -1;
    own_cast = !cast_enabled();
    if (own_cast && cast_set_enabled(1) != 0) {
        own_cast = 0;
        snprintf(why, sizeof why, "The V1 could not serve the sound");
        return;
    }
    state = T_GOING;
    if (send_throw() != 0)
        ended(why[0] ? why : "Busy, try again");
}

int throwui_on(void) { return state != T_OFF; }

void throwui_stop(void)
{
    if (state == T_OFF)
        return;
    want_stop = 1;                    /* the TV is told in roomui_tick, off this thread */
    ended(NULL);
}

const char *throwui_state(void) { return state == T_OFF ? "Off" : on_tv.name; }

void throwui_open(long now_ms)
{
    (void)now_ms;
    char u[128];
    cur = 0;
    why[0] = '\0';
    if (cast_url_iface(iface(), u, sizeof u) == 0)
        (void)begin(J_FIND);
}

int throwui_volume(int dir)
{
    if (state != T_ON || !on_tv.has_rc || on_tv.volume < 0)
        return 0;
    int v = on_tv.volume + dir * VOL_STEP;
    on_tv.volume = want_vol = v < 0 ? 0 : v > 100 ? 100 : v;
    return 1;
}

static int same_tv(const room_renderer_t *a, const room_renderer_t *b)
{
    return a->port == b->port && strcmp(a->host, b->host) == 0 && strcmp(a->avt_path, b->avt_path) == 0;
}

int throwui_action(action_t a, long now_ms)
{
    (void)now_ms;
    room_renderer_t r;
    pthread_mutex_lock(&mu);
    int rows = ntv + 1, busy = job != J_NONE;            /* the last row looks again */
    if (cur >= rows)
        cur = rows - 1;
    if (cur < ntv)
        r = tv[cur];
    pthread_mutex_unlock(&mu);
    if (a == ACT_BACK)
        return 1;
    if (a == ACT_NEXT || a == ACT_PREV) {
        cur = (cur + (a == ACT_NEXT ? 1 : rows - 1)) % rows;
    } else if (a == ACT_PLAYPAUSE) {
        if (cur == rows - 1) {
            why[0] = '\0';
            (void)begin(J_FIND);
        } else if (state != T_OFF && same_tv(&r, &on_tv)) {
            throwui_stop();
        } else if (busy) {
            snprintf(why, sizeof why, "One moment");
        } else {
            if (state != T_OFF)
                throwui_stop();
            want_stop = 0;            /* the new one gets the sound; the old one runs dry */
            throw_to(&r);
        }
    }
    return 0;
}

static int throw_tick(long now, int playing)
{
    job_t j = running();
    if (want_stop && j == J_NONE) {
        job_tv = on_tv;
        want_stop = 0;
        (void)begin(J_STOP);
        return 1;
    }
    if (state == T_OFF || j != J_NONE)
        return 0;
    if (state == T_GOING) {
        pthread_mutex_lock(&mu);
        int rc = throw_rc;
        if (rc == 0 && !tries)
            on_tv.volume = job_tv.volume;
        pthread_mutex_unlock(&mu);
        if (rc != 0) {
            ended("it does not take the sound");
            return 1;
        }
        state = T_ON;
        lost_at = heard_at = 0;
        wait_ms = FIRST_WAIT_MS;
        return 1;
    }
    if (want_vol >= 0) {
        job_tv = on_tv;
        job_vol = want_vol;
        if (begin(J_VOL) == 0)
            want_vol = -1;
    }
    if (cast_listening()) {
        if (!heard_at)
            heard_at = now;
        if (now - heard_at > 10000)
            tries = 0;
        lost_at = 0;
        wait_ms = LOST_MS;
        return 0;
    }
    heard_at = 0;
    if (!playing) {                   /* a pause: TVs give up by themselves */
        lost_at = 0;
        return 0;
    }
    if (!lost_at)
        lost_at = now;
    if (now - lost_at < wait_ms)
        return 0;
    lost_at = 0;
    if (++tries > MAX_TRIES || send_throw() != 0) {
        ended("stopped listening");
        return 1;
    }
    state = T_GOING;
    return 1;
}

void throwui_draw(void)
{
    char l[64], r[24] = "", v[16], u[128];
    static room_renderer_t t[ROOM_MAX_RENDERERS];
    pthread_mutex_lock(&mu);
    int n = ntv, finding = job == J_FIND, done = looked;
    memcpy(t, tv, sizeof t);
    pthread_mutex_unlock(&mu);
    if (cur > n)
        cur = n;
    gfx_clear(C_BG);
    draw_header("THROW TO TV");
    snprintf(l, sizeof l, "%s", why[0] ? why : state == T_ON ? "THE TV PLAYS WITH THE V1" : "MUSIC OVER WI-FI");
    const int offline = cast_url_iface(iface(), u, sizeof u) != 0 && !n;
    if (finding)
        snprintf(r, sizeof r, "LOOKING");
    else if (done && !offline)
        snprintf(r, sizeof r, "%d FOUND", n);
    draw_info(l, why[0] ? C_GOLD : C_DIM, r, finding ? C_GOLD : C_MUTED);
    if (offline) {
        draw_none(PART_TOP, "No Wi-Fi", "Join a network first, in Connect");
        draw_help(finding ? "" : "PLAY: LOOK AGAIN");
        return;
    }
    int top = cur >= VIS ? cur - VIS + 1 : 0;
    for (int i = top; i <= n && i < top + VIS; i++) {
        int y = PART_TOP + (i - top) * PART_ROW2;
        if (i == n) {
            draw_row2(y, i == cur, finding ? "Looking…" : "Look again", "", C_MUTED, "", 0);
            continue;
        }
        int here = state != T_OFF && same_tv(&t[i], &on_tv);
        v[0] = '\0';
        if (here && on_tv.volume >= 0)
            snprintf(v, sizeof v, "VOL %d%%", on_tv.volume);
        draw_row2(y, i == cur, t[i].name, !here ? t[i].host : state == T_GOING ? "Starting…" : "Playing here",
                  here ? C_GOLD : C_MUTED, v, C_GOLD);
    }
    draw_scroll(PART_TOP, VIS * PART_ROW2, top, VIS, n + 1);
    if (!n)
        draw_state(PART_TOP + PART_ROW2, PART_END, "tv", C_BORDER, finding ? "Looking for TVs and speakers" : "None found",
                   finding ? "It takes a few seconds" : "They must be on, on the same Wi-Fi");
    draw_help(cur == n ? "PLAY: LOOK AGAIN"
              : state != T_OFF && same_tv(&t[cur], &on_tv) ? (on_tv.volume >= 0 ? "PLAY: STOP · VOL: ITS VOLUME" : "PLAY: STOP")
              : "PLAY: SEND THE MUSIC THERE");
}

/* ---- Wake a computer ---- */

static char card[256];
static int wcur, forget;
static long wake_ms;

void roomui_set_card(const char *root) { snprintf(card, sizeof card, "%s", root); }

static int has_mac(const uint8_t m[6], int n)
{
    for (int i = 0; i < n; i++)
        if (memcmp(pc[i].mac, m, 6) == 0)
            return 1;
    return 0;
}

/* Under mu. The card's wake.txt, the ones kept on the V1, then who is here now. */
static void wake_load(void)
{
    static room_wol_target_t got[ROOM_MAX_TARGETS];
    char p[320], text[4096];
    npc = 0;
    for (int f = 0; f < 2; f++) {
        if (f == 0)
            snprintf(p, sizeof p, "%s/wake.txt", card);
        else
            settings_path(p, sizeof p, "wake");
        int n = room_load_targets_file(p, got, ROOM_MAX_TARGETS);
        for (int i = 0; i < n && npc < ROOM_MAX_TARGETS; i++)
            if (!has_mac(got[i].mac, npc))
                pc[npc++] = got[i];
    }
    nsaved = npc;
    FILE *f = fopen("/proc/net/arp", "r");
    if (!f)
        return;
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = '\0';
    v1_net_arp_t a[ROOM_MAX_TARGETS];
    int na = v1_netdiag_parse_arp(text, a, ROOM_MAX_TARGETS);
    for (int i = 0; i < na && npc < ROOM_MAX_TARGETS; i++) {
        room_wol_target_t t;
        static const uint8_t zero[6];
        memset(&t, 0, sizeof t);
        if (room_parse_mac(a[i].mac, t.mac) != 0 || memcmp(t.mac, zero, 6) == 0 || has_mac(t.mac, npc))
            continue;
        snprintf(t.name, sizeof t.name, "%s", a[i].ip);
        snprintf(t.ip, sizeof t.ip, "%s", a[i].ip);
        snprintf(t.mac_str, sizeof t.mac_str, "%s", a[i].mac);
        t.awake = 1;
        pc[npc++] = t;
    }
}

/* Keeps pc[i] on the V1, or takes it out (keep 0). Under mu. -1: it is the card's. */
static int wake_keep(int i, int keep)
{
    static room_wol_target_t got[ROOM_MAX_TARGETS];
    char p[320], text[ROOM_MAX_TARGETS * 90] = "";
    settings_path(p, sizeof p, "wake");
    int n = room_load_targets_file(p, got, ROOM_MAX_TARGETS), was = 0;
    size_t l = 0;
    for (int k = 0; k <= n; k++) {
        const room_wol_target_t *t = k < n ? &got[k] : &pc[i];
        int it = memcmp(t->mac, pc[i].mac, 6) == 0;
        if (k < n && it)
            was = 1;
        if (it && (k < n || !keep))
            continue;
        if (l < sizeof text)
            l += (size_t)snprintf(text + l, sizeof text - l, "%s | %s | %s\n", t->name, t->mac_str, t->ip);
    }
    if (!keep && !was)
        return -1;
    settings_write("wake", text);
    return 0;
}

void wakeui_open(long now_ms)
{
    (void)now_ms;
    wcur = forget = 0;
    why[0] = '\0';
    pthread_mutex_lock(&mu);
    if (job != J_WAKE && job != J_LOOK) {
        waking = -1;
        wake_end = 0;
        wake_load();
    }
    pthread_mutex_unlock(&mu);
    (void)begin(J_LOOK);
}

int wakeui_action(action_t a, long now_ms)
{
    pthread_mutex_lock(&mu);
    int n = npc, saved = wcur < nsaved;
    if (a == ACT_BACK && !forget) {
        wake_stop = 1;
        pthread_mutex_unlock(&mu);
        return 1;
    }
    if (a == ACT_BACK || !n) {
        forget = 0;
    } else if (a == ACT_NEXT || a == ACT_PREV) {
        wcur = (wcur + (a == ACT_NEXT ? 1 : n - 1)) % n;
        forget = 0;
    } else if (a == ACT_PLAY_HOLD && saved) {
        forget = 1;
    } else if (a == ACT_PLAYPAUSE && forget) {
        forget = 0;
        if (wake_keep(wcur, 0) != 0)
            snprintf(why, sizeof why, "It is in wake.txt on the card");
        else if (job == J_NONE)
            wake_load();
        if (wcur >= npc)
            wcur = npc ? npc - 1 : 0;
    } else if (a == ACT_PLAYPAUSE && !saved) {
        (void)wake_keep(wcur, 1);
        if (job == J_NONE) {
            uint8_t m[6];
            memcpy(m, pc[wcur].mac, 6);
            wake_load();
            for (int i = 0; i < npc; i++)
                if (memcmp(pc[i].mac, m, 6) == 0) {
                    wcur = i;
                    pc[i].awake = 1;
                }
        }
        snprintf(why, sizeof why, "Kept. Now you can wake it later");
    } else if (a == ACT_PLAYPAUSE) {
        if (job == J_LOOK || (job == J_WAKE && waking != wcur)) {
            wake_stop = 1;            /* the next Play is for this one */
            snprintf(why, sizeof why, "One moment");
        } else if (job == J_NONE) {
            memcpy(job_mac, pc[wcur].mac, 6);
            snprintf(job_ip, sizeof job_ip, "%s", pc[wcur].ip);
            waking = wcur;
            wake_end = 0;
            wake_ms = now_ms;
            why[0] = '\0';
            pthread_mutex_unlock(&mu);
            if (begin(J_WAKE) != 0)
                waking = -1;
            return 0;
        }
    }
    pthread_mutex_unlock(&mu);
    return 0;
}

static long now_seen;

void wakeui_draw(void)
{
    static room_wol_target_t t[ROOM_MAX_TARGETS];
    char l2[64], r[16] = "";
    pthread_mutex_lock(&mu);
    int n = npc, ns = nsaved, w = waking, end = wake_end, going = job == J_WAKE;
    memcpy(t, pc, sizeof t);
    pthread_mutex_unlock(&mu);
    if (wcur >= n)
        wcur = n ? n - 1 : 0;
    gfx_clear(C_BG);
    draw_header("WAKE A PC");
    if (n)
        snprintf(r, sizeof r, "%d / %d", wcur + 1, n);
    draw_info(why[0] ? why : "OVER THE NETWORK", why[0] ? C_GOLD : C_DIM, r, C_MUTED);
    if (!n) {
        draw_none(PART_TOP, "No computers yet", "While one is on, open this: it shows");
        draw_help("");
        return;
    }
    int top = wcur >= VIS ? wcur - VIS + 1 : 0;
    for (int i = top; i < n && i < top + VIS; i++) {
        int sel = i == wcur, hot = 0;
        const char *right = i >= ns ? "" : t[i].awake == 1 ? "ON" : t[i].awake == 0 ? "QUIET" : "";
        if (sel && forget)
            snprintf(l2, sizeof l2, "Forget it? Play: yes, Back: no"), hot = 1;
        else if (i == w && going)
            snprintf(l2, sizeof l2, t[i].ip[0] ? "Waking it, %ld s" : "Sending", (now_seen - wake_ms) / 1000), hot = 1;
        else if (i == w && end == 1)
            snprintf(l2, sizeof l2, "It is awake");
        else if (i == w && end == -1)
            snprintf(l2, sizeof l2, t[i].ip[0] ? "Sent, but it does not answer" : "Sent");
        else
            snprintf(l2, sizeof l2, "%s", i >= ns ? "Here now. Play keeps it" : t[i].ip[0] ? t[i].ip : t[i].mac_str);
        draw_row2(PART_TOP + (i - top) * PART_ROW2, sel, t[i].name, l2, hot ? C_GOLD : C_MUTED, right,
                  t[i].awake == 1 ? C_GOLD : C_DIM);
    }
    draw_scroll(PART_TOP, VIS * PART_ROW2, top, VIS, n);
    draw_help(forget ? "PLAY: FORGET IT" : wcur >= ns ? "PLAY: KEEP IT" : "PLAY: WAKE IT · HOLD: FORGET");
}

/* ---- Both ---- */

int roomui_busy(void) { return state != T_OFF || want_stop || running() != J_NONE; }

int roomui_tick(long now_ms, int playing)
{
    static long drawn_s;
    now_seen = now_ms;
    int d = throw_tick(now_ms, playing);
    pthread_mutex_lock(&mu);
    d |= news;
    news = 0;
    if (job == J_WAKE && now_ms / 1000 != drawn_s) {
        drawn_s = now_ms / 1000;
        d = 1;
    }
    pthread_mutex_unlock(&mu);
    return d;
}

const char *roomui_cursor_name(int wake)
{
    static char s[48];
    pthread_mutex_lock(&mu);
    if (wake)
        snprintf(s, sizeof s, "%s", wcur < npc ? pc[wcur].name : "");
    else
        snprintf(s, sizeof s, "%s", cur < ntv ? tv[cur].name : "Look again");
    pthread_mutex_unlock(&mu);
    return s;
}

void roomui_test(const char *host, unsigned short port, const char *path, const char *ifc)
{
    snprintf(fake.host, sizeof fake.host, "%s", host ? host : "");
    snprintf(fake.path, sizeof fake.path, "%s", path ? path : "");
    snprintf(fake.iface, sizeof fake.iface, "%s", ifc ? ifc : "");
    fake.port = port;
}

void roomui_show(const room_renderer_t *r, int n, int on)
{
    pthread_mutex_lock(&mu);
    if (n)
        memcpy(tv, r, (size_t)n * sizeof *r);
    ntv = n;
    looked = 1;
    pthread_mutex_unlock(&mu);
    cur = 0;
    state = on ? T_ON : T_OFF;
    lost_at = heard_at = 0;
    wait_ms = FIRST_WAIT_MS;
    if (on)
        on_tv = r[0];
}

void roomui_show_wake(const room_wol_target_t *t, int saved, int n)
{
    pthread_mutex_lock(&mu);
    if (n)
        memcpy(pc, t, (size_t)n * sizeof *t);
    npc = n;
    nsaved = saved;
    pthread_mutex_unlock(&mu);
}
