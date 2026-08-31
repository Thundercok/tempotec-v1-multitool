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
#include "ui_theme.h"

#define W 240
#define H 320
#define HDR_H 36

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

static int text_mid(const font_t *f, int x, int box_y, int box_h, const char *s,
                    uint32_t rgb, int max_w)
{
    return gfx_text(f, x, ui_center_base(f, box_y, box_h), s, rgb, max_w);
}

static int text_mid_bold(const font_t *f, int x, int box_y, int box_h, const char *s,
                         uint32_t rgb, int max_w)
{
    int by = ui_center_base(f, box_y, box_h);
    gfx_text(f, x, by, s, rgb, max_w);
    return gfx_text(f, x + 1, by, s, rgb, max_w);
}

static void text_mid_center(const font_t *f, int x, int w, int box_y, int box_h, const char *s,
                            uint32_t rgb)
{
    int tw = gfx_text_width(f, s);
    if (tw > w)
        tw = w;
    gfx_text(f, x + (w - tw) / 2, ui_center_base(f, box_y, box_h), s, rgb, w);
}

static void text_mid_right(const font_t *f, int rx, int box_y, int box_h, const char *s,
                           uint32_t rgb)
{
    int tw = gfx_text_width(f, s);
    gfx_text(f, rx - tw, ui_center_base(f, box_y, box_h), s, rgb, 0);
}

static void draw_reload_header(const char *title, const char *badge, uint32_t badge_col)
{
    int tw = gfx_text_width(&font_g11b, title);
    int rw = tw + 36;
    if (rw < 86)
        rw = 86;
    if (rw > 144)
        rw = 144;
    ui_header_reload(W, HDR_H, rw);
    text_mid(&font_g11b, 14, 0, HDR_H - 1, title, C_FG, rw - 24);
    text_mid_right(&font_g7, W - 14, 0, HDR_H - 1, badge, badge_col);
}

static void draw_footer_hint(const char *left_hint, const char *right_hint)
{
    gfx_rect(0, H - 25, W, 1, C_HAIR);
    gfx_rect(0, H - 24, W, 24, C_WELL);
    if (left_hint && left_hint[0])
        text_mid(&font_g7, 14, H - 24, 24, left_hint, C_DIM, 166);
    if (right_hint && right_hint[0])
        text_mid_right(&font_g7, W - 14, H - 24, 24, right_hint, C_MUTED);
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
    draw_reload_header("WI-FI", badge, s_scanning ? C_GOLD : (s_nap ? C_CYAN : C_MUTED));

    int list_y = HDR_H + 6;
    if (!s_nap) {
        gfx_rect(14, HDR_H + 12, W - 28, 52, C_SURF);
        ui_outline(14, HDR_H + 12, W - 28, 52, C_BORDER);
        gfx_rect(14, HDR_H + 12, 34, 2, C_BLUE);
        gfx_rect(48, HDR_H + 12, 10, 2, C_CYAN);
        text_mid_bold(&font_g11, 22, HDR_H + 18, 18,
                      s_scanning ? "Scanning..." : "No networks found", C_FG, 194);
        text_mid(&font_g7, 22, HDR_H + 40, 14, "Press Play on Scan again to retry", C_DIM, 194);
        list_y = HDR_H + 74;
    }

    /* Flush button-stepped AP list with midnight-azure + royal-blue/cyan focus bar. */
    int total = s_nap + 1;
    int page = (s_cur / WIFI_PAGE) * WIFI_PAGE;
    for (int row = 0; row < WIFI_PAGE && page + row < total; row++) {
        int i = page + row;
        int y = list_y + row * 36;
        int sel = i == s_cur;
        if (sel)
            ui_focus_bar(8, y + 2, W - 16, 32);
        else
            gfx_rect(14, y + 35, W - 28, 1, C_HAIR);

        if (i == s_nap) {
            if (sel)
                text_mid_bold(&font_g11, 18, y + 2, 32, "Scan again", C_FG, 190);
            else
                text_mid(&font_g11, 18, y + 2, 32, "Scan again", C_SOFT, 190);
            continue;
        }
        int joined = strcmp(s_aps[i].ssid, s_link) == 0;
        if (sel)
            text_mid_bold(&font_g11, 18, y + 4, 15, s_aps[i].ssid, C_FG, 118);
        else
            text_mid(&font_g11, 18, y + 4, 15, s_aps[i].ssid, joined ? C_CYAN : C_SOFT, 122);

        char info[48];
        if (joined)
            snprintf(info, sizeof info, "JOINED · %s", s_aps[i].sec);
        else
            snprintf(info, sizeof info, "%s", s_aps[i].sec);
        uint32_t info_c = sel ? (joined ? C_GOLD : C_SOFT) : (joined ? C_CYAN : C_DIM);
        text_mid(&font_g7, 18, y + 20, 12, info, info_c, 118);

        int bar_x = sel ? W - 78 : W - 72;
        int dbm_rx = sel ? W - 22 : W - 14;
        ui_signal_bars(bar_x, y + 13, s_aps[i].rssi, sel);
        char dbm[16];
        snprintf(dbm, sizeof dbm, "%d dBm", s_aps[i].rssi);
        text_mid_right(&font_g7, dbm_rx, y + 2, 32, dbm, sel ? C_CYAN : C_MUTED);
    }

    /* Sharp 90-degree hairline-framed BSSID details panel. */
    gfx_rect(14, 224, W - 28, 64, C_SURF);
    ui_outline(14, 224, W - 28, 64, C_BORDER);
    gfx_rect(14, 224, 34, 2, C_BLUE);
    gfx_rect(48, 224, 10, 2, C_CYAN);
    if (s_cur < s_nap) {
        char b1[64], b2[64];
        snprintf(b1, sizeof b1, "BSSID %s", s_aps[s_cur].bssid);
        snprintf(b2, sizeof b2, "CH %d · %d APs · Scans %d",
                 s_aps[s_cur].freq >= 5000 ? (s_aps[s_cur].freq - 5000) / 5
                                           : (s_aps[s_cur].freq - 2407) / 5,
                 s_nap, s_scans);
        text_mid(&font_g9, 22, 230, 16, b1, C_FG, 196);
        text_mid(&font_g7, 22, 248, 14, b2, C_MUTED, 196);
    }
    if (s_msg[0])
        text_mid(&font_g7, 22, 266, 14, s_msg, C_GOLD, 196);
    else
        text_mid(&font_g7, 22, 266, 14, s_link[0] ? s_link : "Not joined",
                 s_link[0] ? C_CYAN : C_DIM, 196);

    draw_footer_hint(s_cur == s_nap ? "PLAY: SCAN" : "PREV / NEXT · PLAY: JOIN", "BACK");
}

static void draw_pass(void)
{
    draw_reload_header("JOIN", "PASSWORD", C_CYAN);
    text_mid(&font_g9, 14, HDR_H + 6, 16, s_target, C_FG, 212);

    /* Crisp sharp-cornered masked entry field with ice-cyan caret. */
    gfx_rect(14, 62, W - 28, 30, C_SURF);
    ui_outline(14, 62, W - 28, 30, C_BORDER);
    char shown[WIFI_PASS_MAX + 1];
    for (int i = 0; i < s_pass_len; i++)
        shown[i] = (i == s_pass_len - 1) ? s_pass[i] : '*';
    shown[s_pass_len] = '\0';
    int cx = 20;
    if (s_pass_len) {
        cx = text_mid(&font_g11, 20, 62, 30, shown, C_FG, 162) + 3;
    } else {
        text_mid(&font_g9, 25, 62, 30, "type the password", C_DIM, 162);
    }
    gfx_rect(cx, 69, 2, 16, C_GOLD);
    char count[12];
    snprintf(count, sizeof count, "%d/%d", s_pass_len, WIFI_PASS_MAX);
    text_mid_right(&font_g7, W - 20, 62, 30, count, C_DIM);

    /* Button-driven 7-cell character reel: active center cell in P3R royal blue
     * crowned with a surgical P4 yellow glow bar. */
    gfx_rect(0, 120, W, 48, C_SURF);
    gfx_rect(0, 120, W, 1, C_HAIR);
    gfx_rect(0, 167, W, 1, C_HAIR);
    for (int k = -3; k <= 3; k++) {
        int idx = (s_tok + k + N_TOK) % N_TOK;
        int x = 15 + (k + 3) * 30;
        int cur = k == 0;
        char lab[8];
        tok_label(idx, lab, sizeof lab);
        if (cur) {
            gfx_rect(x, 114, 30, 60, C_BLUE);
            gfx_rect(x, 114, 30, 2, C_GOLD);
            gfx_rect(x, 116, 30, 1, C_GOLD_GLOW);
            text_mid_center(lab[1] ? &font_g9 : &font_g11b, x, 30, 116, 58, lab, C_FG);
        } else {
            uint32_t col = (k == -1 || k == 1) ? C_MUTED : C_DIM;
            text_mid_center(lab[1] ? &font_g7 : &font_g11, x, 30, 120, 48, lab, col);
        }
    }

    char what[48];
    if (s_tok == TOK_DEL)
        snprintf(what, sizeof what, "Delete the last character");
    else if (s_tok == TOK_OK)
        snprintf(what, sizeof what, "Join %s", s_target);
    else
        snprintf(what, sizeof what, "Add \"%c\"", k_chars[s_tok]);
    text_mid(&font_g9, 14, 194, 16, what, C_FG, 212);

    if (s_msg[0])
        text_mid(&font_g7, 14, 222, 14, s_msg, C_GOLD, 212);
    text_mid(&font_g7, 14, 250, 14, "Prev / Next: step reel · Play: add", C_DIM, 212);
    text_mid(&font_g7, 14, 266, 14, "Step to OK and press Play to join", C_DIM, 212);

    draw_footer_hint("PREV / NEXT · PLAY: ADD", "BACK");
}

static void draw_join(void)
{
    draw_reload_header("JOIN", "WAIT", C_GOLD);
    ui_slant_bar(14, 78, 42, 4, C_BLUE);
    ui_slant_bar(58, 78, 10, 4, C_CYAN);
    text_mid_bold(&font_g11, 14, 96, 18, "Connecting...", C_FG, 212);
    text_mid(&font_g9, 14, 122, 16, s_target, C_MUTED, 212);
    text_mid(&font_g7, 14, 148, 14, "wpa_supplicant on wlan0", C_DIM, 212);
    text_mid(&font_g7, 14, 166, 14, "Gives up after 20 s", C_DIM, 212);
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
