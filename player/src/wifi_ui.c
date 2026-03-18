/*
 * wifi_ui.c — Wi-Fi screens under Settings (240x320 Reload UI).
 *
 * The radio is driven only through wpa_cli on wlan0:
 *   - scan_results for the list, add/set/select_network to join,
 *     status to see when the link is up.
 * /etc/wpa_supplicant.conf is read-only on the V1, so a joined network
 * lasts until the next reboot.
 */
#include "wifi_ui.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "font_data.h"
#include "gfx.h"

#define W 240
#define H 320
#define HDR_H 34

/* Reload palette */
#define C_BG      RGB(0x05, 0x08, 0x11)
#define C_CAVITY  RGB(0x08, 0x0D, 0x1B)
#define C_SURF    RGB(0x0C, 0x14, 0x28)
#define C_SURFHI  RGB(0x13, 0x21, 0x42)
#define C_HAIR    RGB(0x1D, 0x2D, 0x52)
#define C_ACCENT  RGB(0x25, 0x63, 0xEB)
#define C_SECOND  RGB(0x38, 0xBD, 0xF8)
#define C_HOT     RGB(0xFA, 0xCC, 0x15)
#define C_OK      RGB(0x22, 0xC5, 0x5E)
#define C_FG      RGB(0xF4, 0xF7, 0xFC)
#define C_MUTED   RGB(0x98, 0xAE, 0xCB)
#define C_DIM     RGB(0x5C, 0x73, 0x96)

#define WIFI_IFACE "wlan0"
#define WIFI_CTRL_SOCK "/var/run/wpa_supplicant/" WIFI_IFACE
#define WIFI_PAGE 5          /* list rows per screen */
#define WIFI_MAX_APS 16
#define WIFI_SSID_MAX 33
#define WIFI_PASS_MAX 63
#define WIFI_PASS_MIN 8
#define WIFI_SCAN_MS 4000    /* a scan takes a few seconds */
#define WIFI_JOIN_MS 20000

/* Password characters. No quote, backslash, dollar or backtick: the
 * passphrase goes through a shell command, inside single quotes. */
static const char k_chars[] =
    "abcdefghijklmnopqrstuvwxyz"
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "0123456789"
    " !#%&()*+,-./:;<=>?@[]^_{|}~";
#define N_CHARS ((int)(sizeof k_chars - 1))
#define TOK_DEL N_CHARS
#define TOK_OK (N_CHARS + 1)
#define N_TOK (N_CHARS + 2)

typedef enum { WS_LIST = 0, WS_PASS, WS_JOIN } wifi_scr_t;

typedef struct { char ssid[WIFI_SSID_MAX]; char bssid[18]; int freq; int rssi; char sec[8]; } wifi_ap_t;

static wifi_scr_t s_scr = WS_LIST;
static wifi_ap_t s_aps[WIFI_MAX_APS];
static int s_nap = 0;
static int s_cur = 0;               /* 0..s_nap; s_nap is the "Scan again" row */
static int s_scanning = 0;
static int s_scan_pending = 0;      /* set on scan start; due time comes from the next tick */
static long s_scan_due = 0;
static int s_scans = 0;
static long s_last_tick = 0;
static char s_msg[64] = "";
static char s_link[WIFI_SSID_MAX] = "";   /* joined network, "" if none */

/* Password entry and join */
static char s_target[WIFI_SSID_MAX];
static char s_target_sec[8];
static char s_pass[WIFI_PASS_MAX + 1];
static int s_pass_len = 0;
static int s_tok = 0;
static int s_net_id = -1;           /* wpa_supplicant id of the network being joined */
static int s_join_pending = 0;
static long s_join_due = 0;

static void text_at(const font_t *f, int x, int y, const char *s, uint32_t rgb, int max_w)
{
    gfx_text(f, x, y + f->ascent, s, rgb, max_w);
}

static void text_right(const font_t *f, int rx, int y, const char *s, uint32_t rgb)
{
    int tw = gfx_text_width(f, s);
    text_at(f, rx - tw, y, s, rgb, 0);
}

static void outline(int x, int y, int w, int h, uint32_t rgb)
{
    gfx_rect(x, y, w, 1, rgb);
    gfx_rect(x, y + h - 1, w, 1, rgb);
    gfx_rect(x, y, 1, h, rgb);
    gfx_rect(x + w - 1, y, 1, h, rgb);
}

static void draw_ribbon_header(const char *title, const char *badge, uint32_t badge_col)
{
    gfx_rect(0, 0, W, HDR_H, C_CAVITY);
    /* Slanted Reload cobalt ribbon on left */
    for (int row = 0; row < HDR_H; row++) {
        int rw = 148 - (row * 10) / HDR_H;
        gfx_rect(0, row, rw, 1, C_ACCENT);
        gfx_rect(rw + 3, row, 2, 1, C_SECOND);
    }
    text_at(&font_g11b, 10, 10, title, C_FG, 130);
    text_right(&font_g7, W - 8, 13, badge, badge_col);
    gfx_rect(0, HDR_H - 1, W, 1, C_HAIR);
}

static void draw_footer_hint(const char *left_hint, const char *right_hint)
{
    gfx_rect(0, H - 22, W, 22, C_CAVITY);
    gfx_rect(0, H - 22, W, 1, C_HAIR);
    text_at(&font_g7, 8, H - 15, left_hint, C_MUTED, 170);
    if (right_hint)
        text_right(&font_g7, W - 8, H - 15, right_hint, C_SECOND);
}

static void set_msg(const char *s)
{
    snprintf(s_msg, sizeof s_msg, "%s", s);
}

static int is_open(const char *sec)
{
    return strcmp(sec, "OPEN") == 0;
}

static int sec_known(const char *sec)
{
    return strcmp(sec, "WEP") != 0;
}

/* ---- wpa_cli (device only; host builds stub the radio out) ---- */

#ifdef PLAYER_DEVICE
/* Runs `wpa_cli -i wlan0 <args>`. The reply goes to out (may be NULL).
 * Returns 0 if wpa_cli ran, -1 if not. Reply text decides success. */
static int wpa_cli_run(const char *args, char *out, size_t outsz)
{
    char cmd[384];
    char drain[256];
    snprintf(cmd, sizeof cmd, "wpa_cli -i " WIFI_IFACE " %s 2>/dev/null", args);
    FILE *p = popen(cmd, "r");
    if (!p)
        return -1;
    size_t n = 0;
    if (out && outsz) {
        while (n + 1 < outsz) {
            size_t r = fread(out + n, 1, outsz - 1 - n, p);
            if (r == 0)
                break;
            n += r;
        }
        out[n] = '\0';
    }
    while (fread(drain, 1, sizeof drain, p) > 0)
        ;
    pclose(p);
    return 0;
}

/* 1 if the reply says OK, not FAIL. */
static int wpa_ok(const char *args)
{
    char buf[64];
    if (wpa_cli_run(args, buf, sizeof buf) != 0)
        return 0;
    return strstr(buf, "FAIL") == NULL && strstr(buf, "OK") != NULL;
}

/* Bring the radio up and start wpa_supplicant if the stock stack has not. */
static void wifi_ensure_up(void)
{
    if (access(WIFI_CTRL_SOCK, F_OK) != 0) {
        (void)system("ip link set " WIFI_IFACE " up");
        (void)system("wpa_supplicant -B -i " WIFI_IFACE
                     " -c /etc/wpa_supplicant.conf -P /var/run/wpa.pid");
    }
}

static const char *wifi_security(const char *flags)
{
    if (strstr(flags, "SAE")) return "WPA3";
    if (strstr(flags, "WPA2")) return "WPA2";
    if (strstr(flags, "WPA")) return "WPA";
    if (strstr(flags, "WEP")) return "WEP";
    return "OPEN";
}

/* Insert one scan line into s_aps: one row per SSID, strongest kept,
 * list sorted strongest first. */
static void wifi_add_ap(const char *ssid, const char *bssid, int freq, int rssi, const char *sec)
{
    int at = -1;
    for (int i = 0; i < s_nap; i++)
        if (strcmp(s_aps[i].ssid, ssid) == 0) { at = i; break; }
    if (at < 0) {
        if (s_nap >= WIFI_MAX_APS)
            return;
        at = s_nap++;
    } else if (s_aps[at].rssi >= rssi) {
        return;
    }
    wifi_ap_t *ap = &s_aps[at];
    snprintf(ap->ssid, sizeof ap->ssid, "%s", ssid);
    snprintf(ap->bssid, sizeof ap->bssid, "%s", bssid);
    ap->freq = freq;
    ap->rssi = rssi;
    snprintf(ap->sec, sizeof ap->sec, "%s", sec);
    for (int i = at; i > 0 && s_aps[i].rssi > s_aps[i - 1].rssi; i--) {
        wifi_ap_t t = s_aps[i];
        s_aps[i] = s_aps[i - 1];
        s_aps[i - 1] = t;
    }
}

/* Read `wpa_cli scan_results`: bssid, freq, signal, flags, ssid (tab-separated). */
static void wifi_read_results(void)
{
    static char res[6144];
    s_nap = 0;
    s_cur = 0;
    if (wpa_cli_run("scan_results", res, sizeof res) != 0)
        return;
    char *line = res;
    int first = 1;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl)
            *nl = '\0';
        if (first) {
            first = 0;
        } else {
            char *f[5];
            int nf = 0;
            char *p = line;
            f[nf++] = p;
            while (nf < 5) {
                char *tab = strchr(p, '\t');
                if (!tab)
                    break;
                *tab = '\0';
                p = tab + 1;
                f[nf++] = p;
            }
            if (nf == 5 && f[4][0])
                wifi_add_ap(f[4], f[0], atoi(f[1]), atoi(f[2]), wifi_security(f[3]));
        }
        if (!nl)
            break;
        line = nl + 1;
    }
}

/* 1 if the link is up on the network we are joining. */
static int wifi_link_up(void)
{
    char buf[512];
    if (wpa_cli_run("status", buf, sizeof buf) != 0)
        return 0;
    char want[WIFI_SSID_MAX + 8];
    snprintf(want, sizeof want, "ssid=%s", s_target);
    int state_ok = strstr(buf, "wpa_state=COMPLETED") != NULL;
    int ssid_ok = 0;
    for (char *line = buf; line && *line;) {
        char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line) : strlen(line);
        if (len == strlen(want) && strncmp(line, want, len) == 0)
            ssid_ok = 1;
        line = nl ? nl + 1 : NULL;
    }
    return state_ok && ssid_ok;
}

/* Current link name for the Settings row. */
static void wifi_read_link(void)
{
    char buf[512];
    s_link[0] = '\0';
    if (wpa_cli_run("status", buf, sizeof buf) != 0)
        return;
    if (strstr(buf, "wpa_state=COMPLETED") == NULL)
        return;
    char *p = strstr(buf, "\nssid=");
    if (p) {
        p += 6;
        size_t n = strcspn(p, "\r\n");
        if (n >= sizeof s_link)
            n = sizeof s_link - 1;
        memcpy(s_link, p, n);
        s_link[n] = '\0';
    }
}

static void wifi_start_scan(void)
{
    wifi_ensure_up();
    (void)wpa_cli_run("scan", NULL, 0);
    s_scanning = 1;
    s_scan_pending = 1;
    s_scans++;
}

/* Add the network, set its SSID (hex, so any name is safe), its key,
 * and select it. Returns 0 if wpa_supplicant took every step. */
static int wifi_join_start(void)
{
    char hex[WIFI_SSID_MAX * 2 + 1];
    char args[320];
    char id[32];
    size_t n = strlen(s_target);
    for (size_t i = 0; i < n; i++)
        snprintf(hex + i * 2, 3, "%02x", (unsigned char)s_target[i]);
    hex[n * 2] = '\0';

    if (wpa_cli_run("add_network", id, sizeof id) != 0 || !isdigit((unsigned char)id[0]))
        return -1;
    s_net_id = atoi(id);

    snprintf(args, sizeof args, "set_network %d ssid %s", s_net_id, hex);
    if (!wpa_ok(args)) return -1;
    if (is_open(s_target_sec)) {
        snprintf(args, sizeof args, "set_network %d key_mgmt NONE", s_net_id);
    } else {
        snprintf(args, sizeof args, "set_network %d psk '\"%s\"'", s_net_id, s_pass);
        if (!wpa_ok(args)) return -1;
        if (strcmp(s_target_sec, "WPA3") == 0)
            snprintf(args, sizeof args, "set_network %d key_mgmt SAE", s_net_id);
        else
            args[0] = '\0';
    }
    if (args[0] && !wpa_ok(args)) return -1;

    snprintf(args, sizeof args, "select_network %d", s_net_id);
    return wpa_ok(args) ? 0 : -1;
}

/* Drop the network we were joining and re-enable the others. */
static void wifi_join_undo(void)
{
    char args[64];
    if (s_net_id >= 0) {
        snprintf(args, sizeof args, "remove_network %d", s_net_id);
        (void)wpa_ok(args);
    }
    (void)wpa_ok("enable_network all");
    s_net_id = -1;
}
#else
/* Host builds: no radio. */
static void wifi_ensure_up(void) {}
static void wifi_start_scan(void)
{
    s_scanning = 1;
    s_scan_pending = 1;
    s_scans++;
}
static void wifi_read_results(void)
{
    s_cur = 0;
}
static int wifi_link_up(void) { return 0; }
static void wifi_read_link(void) { s_link[0] = '\0'; }
static int wifi_join_start(void) { return -1; }
static void wifi_join_undo(void) {}
#endif

/* ---- screens ---- */

static void join_begin(void)
{
    snprintf(s_target, sizeof s_target, "%s", s_aps[s_cur].ssid);
    snprintf(s_target_sec, sizeof s_target_sec, "%s", s_aps[s_cur].sec);
    s_pass[0] = '\0';
    s_pass_len = 0;
    s_tok = 0;
    s_scr = WS_PASS;
    set_msg("");
}

/* Try the join now. On success the screen waits for the link. */
static void join_go(void)
{
    if (wifi_join_start() != 0) {
        wifi_join_undo();
        char m[64];
        snprintf(m, sizeof m, "Could not join %s", s_target);
        set_msg(m);
        s_scr = WS_LIST;
        return;
    }
    s_join_pending = 1;
    s_scr = WS_JOIN;
    set_msg("");
}

static void join_finish(int ok)
{
    if (ok) {
        snprintf(s_link, sizeof s_link, "%s", s_target);
        char m[64];
        snprintf(m, sizeof m, "Joined %s", s_target);
        set_msg(m);
        s_net_id = -1;
        s_scr = WS_LIST;
        wifi_start_scan();
    } else {
        wifi_join_undo();
        char m[64];
        snprintf(m, sizeof m, "No link to %s", s_target);
        set_msg(m);
        s_scr = WS_LIST;
    }
}

void wifi_open(void)
{
    s_scr = WS_LIST;
    set_msg("");
    wifi_ensure_up();
    wifi_read_link();
    wifi_start_scan();
}

static void tok_label(int t, char *out, unsigned size)
{
    if (t == TOK_DEL)
        snprintf(out, size, "DEL");
    else if (t == TOK_OK)
        snprintf(out, size, "OK");
    else
        snprintf(out, size, "%c", k_chars[t]);
}

int wifi_action(action_t a)
{
    if (s_scr == WS_LIST) {
        int total = s_nap + 1;
        if (a == ACT_NEXT) {
            s_cur = (s_cur + 1) % total;
        } else if (a == ACT_PREV) {
            s_cur = (s_cur + total - 1) % total;
        } else if (a == ACT_PLAYPAUSE) {
            if (s_cur == s_nap) {
                if (!s_scanning) wifi_start_scan();
            } else if (!sec_known(s_aps[s_cur].sec)) {
                set_msg("WEP networks are not supported");
            } else if (strcmp(s_aps[s_cur].ssid, s_link) == 0) {
                set_msg("Already joined");
            } else if (is_open(s_aps[s_cur].sec)) {
                join_begin();
                join_go();
            } else {
                join_begin();
            }
        } else if (a == ACT_BACK) {
            return 1;
        }
        return 0;
    }

    if (s_scr == WS_PASS) {
        if (a == ACT_NEXT) {
            s_tok = (s_tok + 1) % N_TOK;
        } else if (a == ACT_PREV) {
            s_tok = (s_tok + N_TOK - 1) % N_TOK;
        } else if (a == ACT_PLAYPAUSE) {
            if (s_tok == TOK_DEL) {
                if (s_pass_len > 0)
                    s_pass[--s_pass_len] = '\0';
            } else if (s_tok == TOK_OK) {
                if (s_pass_len < WIFI_PASS_MIN)
                    set_msg("Password needs 8 or more characters");
                else
                    join_go();
            } else if (s_pass_len < WIFI_PASS_MAX) {
                s_pass[s_pass_len++] = k_chars[s_tok];
                s_pass[s_pass_len] = '\0';
            }
        } else if (a == ACT_BACK) {
            s_scr = WS_LIST;
            set_msg("");
        }
        return 0;
    }

    /* WS_JOIN: waiting for the link. BACK cancels. */
    if (a == ACT_BACK) {
        wifi_join_undo();
        set_msg("Cancelled");
        s_scr = WS_LIST;
    }
    return 0;
}

int wifi_tick(long now_ms)
{
    if (now_ms - s_last_tick < 90)
        return 0;
    s_last_tick = now_ms;

    if (s_scan_pending) {
        s_scan_pending = 0;
        s_scan_due = now_ms + WIFI_SCAN_MS;
    }
    if (s_scanning && now_ms >= s_scan_due) {
        s_scanning = 0;
        wifi_read_results();
        return 1;
    }

    if (s_scr == WS_JOIN) {
        if (s_join_pending) {
            s_join_pending = 0;
            s_join_due = now_ms + WIFI_JOIN_MS;
        }
        if (wifi_link_up()) {
            join_finish(1);
            return 1;
        }
        if (now_ms >= s_join_due) {
            join_finish(0);
            return 1;
        }
    }
    return 0;
}

int wifi_wait_ms(void)
{
    if (s_scr == WS_JOIN)
        return 300;
    return s_scanning ? 90 : 250;
}

void wifi_link_label(char *out, unsigned size)
{
    snprintf(out, size, "%s", s_link[0] ? s_link : "Off");
}

const char *wifi_screen_name(void)
{
    switch (s_scr) {
    case WS_PASS: return "wifi:pass";
    case WS_JOIN: return "wifi:connect";
    default:      return "wifi";
    }
}

const char *wifi_cursor_name(void)
{
    switch (s_scr) {
    case WS_PASS: {
        static char t[8];
        tok_label(s_tok, t, sizeof t);
        return t;
    }
    case WS_JOIN: return s_target;
    default:
        return s_cur == s_nap ? "Scan again" : s_aps[s_cur].ssid;
    }
}

void wifi_test_add_ap(const char *ssid, const char *sec, int rssi)
{
    if (s_nap >= WIFI_MAX_APS)
        return;
    wifi_ap_t *ap = &s_aps[s_nap++];
    snprintf(ap->ssid, sizeof ap->ssid, "%s", ssid);
    snprintf(ap->bssid, sizeof ap->bssid, "00:00:00:00:00:00");
    ap->freq = 2412;
    ap->rssi = rssi;
    snprintf(ap->sec, sizeof ap->sec, "%s", sec);
}

static void draw_list(void)
{
    char badge[16];
    snprintf(badge, sizeof badge, "%s", s_scanning ? "SCANNING" : (s_nap ? "LIVE" : "IDLE"));
    draw_ribbon_header("WI-FI", badge, s_scanning ? C_HOT : C_OK);

    if (!s_nap) {
        gfx_rect(8, HDR_H + 6, W - 16, 60, C_SURF);
        text_at(&font_g11, 18, HDR_H + 16,
                s_scanning ? "Scanning..." : "No networks found", C_FG, 200);
        text_at(&font_g7, 18, HDR_H + 40, "Pick Scan again to retry", C_DIM, 200);
    }

    int total = s_nap + 1;
    int page = (s_cur / WIFI_PAGE) * WIFI_PAGE;
    for (int row = 0; row < WIFI_PAGE && page + row < total; row++) {
        int i = page + row;
        int y = HDR_H + 6 + row * 36;
        int sel = i == s_cur;
        gfx_rect(8, y, W - 16, 32, sel ? C_SURFHI : C_SURF);
        if (sel) gfx_rect(8, y, 3, 32, C_SECOND);
        if (i == s_nap) {
            text_at(&font_g9, 16, y + 10, "Scan again", sel ? C_FG : C_MUTED, 200);
            continue;
        }
        int joined = strcmp(s_aps[i].ssid, s_link) == 0;
        text_at(&font_g9, 16, y + 4, s_aps[i].ssid, sel ? C_FG : C_MUTED, 140);
        char info[48];
        if (joined)
            snprintf(info, sizeof info, "JOINED · %s", s_aps[i].sec);
        else
            snprintf(info, sizeof info, "%s", s_aps[i].sec);
        text_at(&font_g7, 16, y + 19, info,
                joined ? C_OK : is_open(s_aps[i].sec) ? C_HOT : C_DIM, 130);
        char dbm[16];
        snprintf(dbm, sizeof dbm, "%d dBm", s_aps[i].rssi);
        text_right(&font_g7, W - 14, y + 11, dbm,
                   s_aps[i].rssi > -55 ? C_OK : C_SECOND);
    }

    /* Details box: the selected network, or the status line */
    gfx_rect(8, 224, W - 16, 56, C_CAVITY);
    if (s_cur < s_nap) {
        char b1[64], b2[64];
        snprintf(b1, sizeof b1, "BSSID: %s", s_aps[s_cur].bssid);
        snprintf(b2, sizeof b2, "CH %d · Found %d · Scans %d",
                 s_aps[s_cur].freq >= 5000 ? (s_aps[s_cur].freq - 5000) / 5
                                           : (s_aps[s_cur].freq - 2407) / 5,
                 s_nap, s_scans);
        text_at(&font_g9, 14, 230, b1, C_FG, 212);
        text_at(&font_g7, 14, 252, b2, C_MUTED, 212);
    }
    if (s_msg[0])
        text_at(&font_g7, 14, 268, s_msg, C_HOT, 212);
    else
        text_at(&font_g7, 14, 268, s_link[0] ? s_link : "Not joined", C_OK, 212);

    draw_footer_hint(s_cur == s_nap ? "PLAY: SCAN" : "UP/DN: PICK · PLAY: JOIN", "BACK");
}

static void draw_pass(void)
{
    draw_ribbon_header("JOIN", "PASSWORD", C_HOT);
    text_at(&font_g9, 10, HDR_H + 8, s_target, C_FG, 220);

    /* Masked entry: last character shown, the rest as stars */
    gfx_rect(8, 62, W - 16, 30, C_CAVITY);
    char shown[WIFI_PASS_MAX + 1];
    for (int i = 0; i < s_pass_len; i++)
        shown[i] = (i == s_pass_len - 1) ? s_pass[i] : '*';
    shown[s_pass_len] = '\0';
    if (s_pass_len)
        text_at(&font_g11, 14, 68, shown, C_FG, 180);
    else
        text_at(&font_g9, 14, 70, "type the password", C_DIM, 180);
    char count[12];
    snprintf(count, sizeof count, "%d/%d", s_pass_len, WIFI_PASS_MAX);
    text_right(&font_g7, W - 14, 74, count, C_DIM);

    /* Character strip: 7 cells, the current one in the middle */
    for (int k = -3; k <= 3; k++) {
        int idx = (s_tok + k + N_TOK) % N_TOK;
        int x = 9 + (k + 3) * 32;
        int cur = k == 0;
        char lab[8];
        tok_label(idx, lab, sizeof lab);
        if (cur) {
            gfx_rect(x, 118, 30, 52, C_SURFHI);
            outline(x, 118, 30, 52, C_HOT);
            int tw = gfx_text_width(&font_f18, lab);
            text_at(&font_f18, x + (30 - tw) / 2, 130, lab, C_HOT, 30);
        } else {
            gfx_rect(x, 124, 30, 40, C_SURF);
            int tw = gfx_text_width(&font_g11, lab);
            text_at(&font_g11, x + (30 - tw) / 2, 136, lab, C_DIM, 30);
        }
    }

    char what[48];
    if (s_tok == TOK_DEL)
        snprintf(what, sizeof what, "Delete the last character");
    else if (s_tok == TOK_OK)
        snprintf(what, sizeof what, "Join %s", s_target);
    else
        snprintf(what, sizeof what, "Add \"%c\"", k_chars[s_tok]);
    text_at(&font_g9, 12, 196, what, C_MUTED, 216);

    if (s_msg[0])
        text_at(&font_g7, 12, 226, s_msg, C_HOT, 216);
    text_at(&font_g7, 12, 256, "Pick a character, then PLAY to add it.", C_DIM, 216);
    text_at(&font_g7, 12, 270, "Pick OK at the end to join.", C_DIM, 216);

    draw_footer_hint("UP/DN: PICK · PLAY: ADD", "BACK");
}

static void draw_join(void)
{
    draw_ribbon_header("JOIN", "WAIT", C_HOT);
    text_at(&font_g11b, 14, 96, "Connecting...", C_FG, 210);
    text_at(&font_g9, 14, 124, s_target, C_SECOND, 210);
    text_at(&font_g7, 14, 150, "wpa_supplicant on wlan0", C_DIM, 210);
    text_at(&font_g7, 14, 170, "Gives up after 20 s", C_DIM, 210);
    draw_footer_hint("", "BACK: CANCEL");
}

void wifi_draw(void)
{
    gfx_clear(C_BG);
    switch (s_scr) {
    case WS_PASS: draw_pass(); break;
    case WS_JOIN: draw_join(); break;
    default:      draw_list(); break;
    }
}
