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
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "font_data.h"
#include "gfx.h"
#include "ui_theme.h"

#define W 240
#define H 320
#define HDR_H 36

#define WIFI_IFACE "wlan0"
#define WIFI_CTRL_SOCK "/var/run/wpa_supplicant/" WIFI_IFACE
#define WIFI_PAGE 4          /* list rows per screen */
#define WIFI_MAX_APS 32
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

typedef enum { WS_LIST = 0, WS_PASS, WS_JOIN, WS_DETAIL, WS_RADAR } wifi_scr_t;

typedef struct {
    char ssid[WIFI_SSID_MAX];
    char bssid[18];
    int freq;
    int rssi;
    char sec[8];
    char flags[64];
} wifi_ap_t;

typedef struct {
    int loaded;
    int beacon_int;
    int age;
    int snr;
    int has_noise;
    int noise;
    int est_mbps;
    char caps[24];
    char tsf[24];
    char flags[96];
} wifi_bss_t;

static wifi_scr_t s_scr = WS_LIST;
static wifi_ap_t s_aps[WIFI_MAX_APS];
static int s_nap = 0;
static int s_cur = 0;               /* 0..s_nap; s_nap is the "Scan again" row */
static int s_detail = 0;
static wifi_bss_t s_bss;
static int s_scanning = 0;
static int s_scan_pending = 0;      /* set on scan start; due time comes from the next tick */
static long s_scan_due = 0;
static int s_scans = 0;
static long s_last_tick = 0;
static char s_msg[64] = "";
static char s_link[WIFI_SSID_MAX] = "";   /* joined network, "" if none */
static char s_user_creds_path[128] = "/usr/data/player/wifi.txt";
static char s_creds_path[128] = "/usr/data/mnt/sd_0/wifi.txt";
static char s_csv_path[160] = "/usr/data/mnt/sd_0/wifi_bssids.csv";
static int s_radar_ch = 0;          /* 0 = overview (1..13), 1..13 = inspected channel */
static int s_radar_standalone = 0;  /* 1 when opened from Tools -> Wi-Fi Radar */
static int s_csv_exports = 0;
static int s_auto_join = 0;
static int s_bg_active = 0;
static int s_bg_joining = 0;

/* Passive RSSI baseline from previous scan for sudden-spike detection */
typedef struct {
    char bssid[18];
    int rssi;
} wifi_base_entry_t;
static wifi_base_entry_t s_base[WIFI_MAX_APS];
static int s_nbase = 0;
static int s_has_base = 0;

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
    if (f == &font_g11)
        return gfx_text(&font_g11b, x, ui_center_base(f, box_y, box_h), s, rgb, max_w);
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
    int rw = tw + 24;
    if (rw > 156)
        rw = 156;
    ui_header_reload(W, HDR_H, rw);
    text_mid(&font_g11b, 12, 0, HDR_H - 1, title, C_INK_DARK, rw - 24);
    text_mid_right(&font_g7, W - 12, 0, HDR_H - 1, badge, badge_col);
}

static void draw_footer_hint(const char *left_hint, const char *right_hint)
{
    /* the same bar as draw_help in ui.c */
    gfx_rect(0, H - 26, W, 26, C_WELL);
    gfx_rect(0, H - 26, W, 1, C_HAIR);
    if (left_hint && left_hint[0])
        text_mid(&font_g7, 12, H - 25, 25, left_hint, C_MUTED, 166);
    if (right_hint && right_hint[0])
        text_mid_right(&font_g7, W - 12, H - 25, 25, right_hint, C_FG);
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

static const char *wifi_ap_label(const wifi_ap_t *ap)
{
    return ap->ssid[0] ? ap->ssid : "<hidden>";
}

static int wifi_freq_ch(int freq)
{
    if (freq >= 5000)
        return (freq - 5000) / 5;
    if (freq >= 2412)
        return (freq - 2407) / 5;
    return 0;
}

static void wifi_flags_summary(const char *flags, char *out, size_t size)
{
    static const char *const k_toks[] = {
        "SAE", "PSK", "EAP", "CCMP", "TKIP", "MFP", "PMF", "WPS", "IBSS"
    };
    size_t pos = 0;
    out[0] = '\0';
    for (unsigned i = 0; i < sizeof k_toks / sizeof k_toks[0]; i++) {
        if (!strstr(flags, k_toks[i]))
            continue;
        int n = snprintf(out + pos, size - pos, "%s%s", pos ? " · " : "", k_toks[i]);
        if (n < 0 || pos + (size_t)n >= size)
            break;
        pos += (size_t)n;
    }
}

/* ---- wpa_cli (device only; host builds stub the radio out) ---- */

#ifdef PLAYER_DEVICE
static const char *wifi_security(const char *flags)
{
    if (strstr(flags, "SAE")) return "WPA3";
    if (strstr(flags, "WPA2")) return "WPA2";
    if (strstr(flags, "WPA")) return "WPA";
    if (strstr(flags, "WEP")) return "WEP";
    return "OPEN";
}

/* Insert one scan line into s_aps: one row per BSSID (so multi-AP and hidden
 * networks stay visible), strongest RSSI first. */
static void wifi_add_ap(const char *ssid, const char *bssid, int freq, int rssi, const char *flags)
{
    int at = -1;
    for (int i = 0; i < s_nap; i++)
        if (strcmp(s_aps[i].bssid, bssid) == 0) { at = i; break; }
    if (at < 0) {
        if (s_nap >= WIFI_MAX_APS)
            return;
        at = s_nap++;
    } else if (s_aps[at].rssi >= rssi) {
        return;
    }
    wifi_ap_t *ap = &s_aps[at];
    snprintf(ap->ssid, sizeof ap->ssid, "%.32s", ssid);
    snprintf(ap->bssid, sizeof ap->bssid, "%.17s", bssid);
    ap->freq = freq;
    ap->rssi = rssi;
    snprintf(ap->sec, sizeof ap->sec, "%.7s", wifi_security(flags));
    snprintf(ap->flags, sizeof ap->flags, "%.63s", flags);
    for (int i = at; i > 0 && s_aps[i].rssi > s_aps[i - 1].rssi; i--) {
        wifi_ap_t t = s_aps[i];
        s_aps[i] = s_aps[i - 1];
        s_aps[i - 1] = t;
    }
}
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

static int wifi_up(void)
{
    return access(WIFI_CTRL_SOCK, F_OK) == 0;
}

static void wifi_down(void)
{
    char out[64];
    (void)wpa_cli_run("terminate", out, sizeof out);
    (void)system("ip link set " WIFI_IFACE " down");   /* this cuts the chip's power */
}

/* Read `wpa_cli scan_results`: bssid, freq, signal, flags, ssid (tab-separated). */
static void wifi_read_results(void)
{
    static char res[6144];
    if (s_nap > 0)
        wifi_record_scan_baseline();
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
            if (nf == 5 && f[0][0])
                wifi_add_ap(f[4], f[0], atoi(f[1]), atoi(f[2]), f[3]);
        }
        if (!nl)
            break;
        line = nl + 1;
    }
}

static void wifi_read_bss(const char *bssid)
{
    char args[48];
    static char res[2048];
    memset(&s_bss, 0, sizeof s_bss);
    snprintf(args, sizeof args, "bss %.17s", bssid);
    if (wpa_cli_run(args, res, sizeof res) != 0 || !res[0])
        return;
    s_bss.loaded = 1;
    char *line = res;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl)
            *nl = '\0';
        char *eq = strchr(line, '=');
        if (eq) {
            *eq = '\0';
            const char *k = line;
            const char *v = eq + 1;
            if (strcmp(k, "beacon_int") == 0)
                s_bss.beacon_int = atoi(v);
            else if (strcmp(k, "age") == 0)
                s_bss.age = atoi(v);
            else if (strcmp(k, "snr") == 0)
                s_bss.snr = atoi(v);
            else if (strcmp(k, "noise") == 0) {
                s_bss.noise = atoi(v);
                s_bss.has_noise = 1;
            } else if (strcmp(k, "est_throughput") == 0)
                s_bss.est_mbps = atoi(v) / 1000;
            else if (strcmp(k, "capabilities") == 0)
                snprintf(s_bss.caps, sizeof s_bss.caps, "%.23s", v);
            else if (strcmp(k, "tsf") == 0)
                snprintf(s_bss.tsf, sizeof s_bss.tsf, "%.23s", v);
            else if (strcmp(k, "flags") == 0)
                snprintf(s_bss.flags, sizeof s_bss.flags, "%.95s", v);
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
static int s_test_join_ok = 0;
static int s_test_up;
static void wifi_ensure_up(void) { s_test_up = 1; }
static int wifi_up(void) { return s_test_up; }
static void wifi_down(void) { s_test_up = 0; }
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
static int wifi_link_up(void) { return s_test_join_ok; }
static void wifi_read_link(void) { s_link[0] = '\0'; }
static int wifi_join_start(void) { return s_test_join_ok ? 0 : -1; }
static void wifi_join_undo(void) {}
static void wifi_read_bss(const char *bssid)
{
    (void)bssid;
    memset(&s_bss, 0, sizeof s_bss);
    s_bss.loaded = 1;
    s_bss.beacon_int = 100;
    s_bss.age = 1;
    snprintf(s_bss.caps, sizeof s_bss.caps, "0x0431");
    if (s_detail >= 0 && s_detail < s_nap)
        snprintf(s_bss.flags, sizeof s_bss.flags, "%.95s", s_aps[s_detail].flags);
}
#endif

/* ---- screens ---- */

void wifi_set_creds_path(const char *path)
{
    snprintf(s_creds_path, sizeof s_creds_path, "%s",
             (path && path[0]) ? path : "/usr/data/mnt/sd_0/wifi.txt");
}

void wifi_set_user_creds_path(const char *path)
{
    snprintf(s_user_creds_path, sizeof s_user_creds_path, "%s",
             (path && path[0]) ? path : "/usr/data/player/wifi.txt");
}

void wifi_set_csv_path(const char *path)
{
    snprintf(s_csv_path, sizeof s_csv_path, "%s",
             (path && path[0]) ? path : "/usr/data/mnt/sd_0/wifi_bssids.csv");
}

void wifi_select_channel(int ch)
{
    if (ch < 0)
        ch = 0;
    if (ch > 13)
        ch = 13;
    s_radar_ch = ch;
}

int wifi_selected_channel(void)
{
    return s_radar_ch;
}

int wifi_csv_exports(void)
{
    return s_csv_exports;
}

int wifi_ap_count(void)
{
    return s_nap;
}

int wifi_get_ap(int idx, wifi_ap_info_t *out)
{
    if (!out || idx < 0 || idx >= s_nap)
        return -1;
    memset(out, 0, sizeof *out);
    snprintf(out->ssid, sizeof out->ssid, "%.32s", s_aps[idx].ssid);
    snprintf(out->bssid, sizeof out->bssid, "%.17s", s_aps[idx].bssid);
    out->freq = s_aps[idx].freq;
    out->channel = wifi_freq_ch(s_aps[idx].freq);
    out->rssi = s_aps[idx].rssi;
    snprintf(out->sec, sizeof out->sec, "%.7s", s_aps[idx].sec);
    snprintf(out->flags, sizeof out->flags, "%.63s", s_aps[idx].flags);
    return 0;
}

void wifi_compute_radar(wifi_radar_stats_t *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->n_total = s_nap;

    for (int i = 0; i < s_nap; i++) {
        const wifi_ap_t *ap = &s_aps[i];
        int ch = wifi_freq_ch(ap->freq);

        if (strcmp(ap->sec, "OPEN") == 0)
            out->n_open++;
        else if (strcmp(ap->sec, "WEP") == 0)
            out->n_wep++;
        else if (strcmp(ap->sec, "WPA3") == 0)
            out->n_wpa3++;
        else if (strcmp(ap->sec, "WPA2") == 0)
            out->n_wpa2++;
        else if (strcmp(ap->sec, "WPA") == 0)
            out->n_wpa++;
        else
            out->n_wpa2++;

        if (ap->freq >= 5000) {
            out->n_5g++;
            continue;
        }
        if (ch >= 1 && ch <= 13) {
            out->n_24g++;
            out->ch_count[ch]++;
            /* Convert RSSI (-95..-35 dBm) to a 1..10 radio weight and spread
             * across 802.11b/g/n 20 MHz overlap (+/- 2 channels). */
            int sig = ap->rssi + 100;
            if (sig < 5) sig = 5;
            if (sig > 65) sig = 65;
            int w = (sig * 10 + 32) / 65;
            if (w < 1) w = 1;
            static const int k_ov[3] = { 100, 60, 25 };
            for (int d = -2; d <= 2; d++) {
                int c = ch + d;
                if (c < 1 || c > 13)
                    continue;
                int ad = d < 0 ? -d : d;
                int add = (w * k_ov[ad] + 50) / 100;
                if (add < 1) add = 1;
                out->ch_score[c] += add;
            }
        }
    }

    int max_s = 0;
    for (int c = 1; c <= 13; c++) {
        if (out->ch_score[c] > max_s)
            max_s = out->ch_score[c];
    }
    out->max_score = max_s;

    /* Pick the cleanest non-overlapping 2.4 GHz primary channel in {1, 6, 11}. */
    static const int k_primary[3] = { 1, 6, 11 };
    int best = 1;
    int best_s = out->ch_score[1];
    for (int k = 1; k < 3; k++) {
        int c = k_primary[k];
        if (out->ch_score[c] < best_s) {
            best_s = out->ch_score[c];
            best = c;
        }
    }
    out->best_ch = best;
}

/* Write one RFC 4180 CSV field, stripping CR/LF and neutralizing spreadsheet
 * formula prefixes (=, +, -, @, tab, CR) with a leading apostrophe. */
static int csv_write_field(FILE *f, const char *s)
{
    if (!s)
        s = "";
    if (fputc('"', f) == EOF)
        return -1;
    if (s[0] == '=' || s[0] == '+' || s[0] == '-' ||
        s[0] == '@' || s[0] == '\t' || s[0] == '\r') {
        if (fputc('\'', f) == EOF)
            return -1;
    }
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        if (c == '\r' || c == '\n') {
            if (fputc(' ', f) == EOF)
                return -1;
        } else if (c == '"') {
            if (fputs("\"\"", f) == EOF)
                return -1;
        } else if (c >= 0x20 && c <= 0x7e) {
            if (fputc((int)c, f) == EOF)
                return -1;
        }
    }
    if (fputc('"', f) == EOF)
        return -1;
    return 0;
}

int wifi_export_bssid_csv(const char *path, long unix_ts)
{
    const char *dst = (path && path[0]) ? path : s_csv_path;
    if (!dst || !dst[0])
        return -1;

    struct stat st;
    int need_hdr = (stat(dst, &st) != 0 || st.st_size == 0);

    FILE *f = fopen(dst, "a");
    if (!f)
        return -1;

    int ok = 1;
    if (need_hdr) {
        if (fputs("timestamp,bssid,ssid,channel,freq_mhz,rssi_dbm,security,flags\n", f) == EOF)
            ok = 0;
    }

    long ts = unix_ts > 0 ? unix_ts : (long)time(NULL);
    for (int i = 0; ok && i < s_nap; i++) {
        const wifi_ap_t *ap = &s_aps[i];
        int ch = wifi_freq_ch(ap->freq);
        if (fprintf(f, "%ld,", ts) < 0 ||
            csv_write_field(f, ap->bssid) != 0 ||
            fputc(',', f) == EOF ||
            csv_write_field(f, ap->ssid) != 0 ||
            fprintf(f, ",%d,%d,%d,", ch, ap->freq, ap->rssi) < 0 ||
            csv_write_field(f, ap->sec) != 0 ||
            fputc(',', f) == EOF ||
            csv_write_field(f, ap->flags) != 0 ||
            fputc('\n', f) == EOF) {
            ok = 0;
        }
    }

    if (fclose(f) != 0)
        ok = 0;
    if (!ok)
        return -1;
    s_csv_exports++;
    return s_nap;
}

const char *wifi_alert_type_label(wifi_alert_type_t t)
{
    switch (t) {
    case WIFI_ALERT_EVIL_TWIN:  return "EVIL TWIN";
    case WIFI_ALERT_RSSI_SPIKE: return "RSSI SPIKE";
    case WIFI_ALERT_OPEN:       return "OPEN AP";
    default:                    return "ALERT";
    }
}

void wifi_record_scan_baseline(void)
{
    s_nbase = s_nap < WIFI_MAX_APS ? s_nap : WIFI_MAX_APS;
    for (int i = 0; i < s_nbase; i++) {
        snprintf(s_base[i].bssid, sizeof s_base[i].bssid, "%.17s", s_aps[i].bssid);
        s_base[i].rssi = s_aps[i].rssi;
    }
    s_has_base = 1;
}

void wifi_clear_baseline(void)
{
    s_nbase = 0;
    s_has_base = 0;
}

static int bssid_oui_equal(const char *a, const char *b)
{
    for (int i = 0; i < 8; i++) {
        if (!a[i] || !b[i])
            return 0;
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return 0;
    }
    return 1;
}

static int bssid_equal_ci(const char *a, const char *b)
{
    for (int i = 0; i < 18; i++) {
        unsigned char ca = (unsigned char)tolower((unsigned char)a[i]);
        unsigned char cb = (unsigned char)tolower((unsigned char)b[i]);
        if (ca != cb)
            return 0;
        if (ca == '\0')
            return 1;
    }
    return 1;
}

static int push_alert(wifi_alert_t *out, int max_out, int *count,
                      wifi_alert_type_t type, const wifi_ap_t *ap,
                      int delta_db, const char *detail)
{
    if (!out || !count || *count >= max_out)
        return 0;
    wifi_alert_t *al = &out[(*count)++];
    memset(al, 0, sizeof *al);
    al->type = type;
    snprintf(al->ssid, sizeof al->ssid, "%.32s", ap->ssid[0] ? ap->ssid : "<hidden>");
    snprintf(al->bssid, sizeof al->bssid, "%.17s", ap->bssid);
    al->channel = wifi_freq_ch(ap->freq);
    al->rssi = ap->rssi;
    al->delta_db = delta_db;
    snprintf(al->detail, sizeof al->detail, "%.47s", detail ? detail : "");
    return 1;
}

int wifi_compute_watchlist(wifi_alert_t *out, int max_out)
{
    if (!out || max_out <= 0)
        return 0;
    int n = 0;

    /* 1. Evil-Twin detection: identical non-empty SSID across 2+ distinct BSSIDs
     * with differing security (e.g. OPEN clone of WPA2/WPA3) or differing OUI. */
    int seen_ssid[WIFI_MAX_APS];
    memset(seen_ssid, 0, sizeof seen_ssid);
    for (int i = 0; i < s_nap && n < max_out; i++) {
        if (seen_ssid[i] || !s_aps[i].ssid[0])
            continue;
        int sec_mismatch = 0;
        int oui_mismatch = 0;
        int bssid_count = 1;
        int suspect = i;
        for (int j = i + 1; j < s_nap; j++) {
            if (strcmp(s_aps[i].ssid, s_aps[j].ssid) != 0)
                continue;
            seen_ssid[j] = 1;
            if (bssid_equal_ci(s_aps[i].bssid, s_aps[j].bssid))
                continue;
            bssid_count++;
            if (strcmp(s_aps[i].sec, s_aps[j].sec) != 0) {
                sec_mismatch = 1;
                if (is_open(s_aps[j].sec))
                    suspect = j;
            }
            if (!bssid_oui_equal(s_aps[i].bssid, s_aps[j].bssid)) {
                oui_mismatch = 1;
                if (!sec_mismatch)
                    suspect = j;
            }
        }
        if (bssid_count >= 2 && (sec_mismatch || oui_mismatch)) {
            char desc[48];
            if (sec_mismatch)
                snprintf(desc, sizeof desc, "Security mismatch (%s clone)", s_aps[suspect].sec);
            else
                snprintf(desc, sizeof desc, "OUI mismatch (%d BSSIDs)", bssid_count);
            push_alert(out, max_out, &n, WIFI_ALERT_EVIL_TWIN, &s_aps[suspect], 0, desc);
        }
    }

    /* 2. Sudden RSSI spike detection vs prior scan baseline */
    if (s_has_base) {
        for (int i = 0; i < s_nap && n < max_out; i++) {
            int found = 0;
            int prev_rssi = 0;
            for (int b = 0; b < s_nbase; b++) {
                if (bssid_equal_ci(s_aps[i].bssid, s_base[b].bssid)) {
                    found = 1;
                    prev_rssi = s_base[b].rssi;
                    break;
                }
            }
            if (found) {
                int delta = s_aps[i].rssi - prev_rssi;
                if (delta >= 15) {
                    char desc[48];
                    snprintf(desc, sizeof desc, "+%d dBm jump (%d->%d)",
                             delta, prev_rssi, s_aps[i].rssi);
                    push_alert(out, max_out, &n, WIFI_ALERT_RSSI_SPIKE, &s_aps[i], delta, desc);
                }
            } else if (s_aps[i].rssi >= -35) {
                char desc[48];
                snprintf(desc, sizeof desc, "Sudden close-range AP (%d dBm)", s_aps[i].rssi);
                push_alert(out, max_out, &n, WIFI_ALERT_RSSI_SPIKE, &s_aps[i], 0, desc);
            }
        }
    }

    /* 3. Unexpected OPEN APs */
    for (int i = 0; i < s_nap && n < max_out; i++) {
        if (!is_open(s_aps[i].sec))
            continue;
        push_alert(out, max_out, &n, WIFI_ALERT_OPEN, &s_aps[i], 0, "Unencrypted OPEN beacon");
    }

    return n;
}

static int wifi_creds_safe(const char *pass)
{
    for (const unsigned char *p = (const unsigned char *)pass; *p; p++) {
        if (*p < 0x20 || *p > 0x7e || strchr("'\"\\$`", *p) != NULL)
            return 0;
    }
    return 1;
}

/* Look up SSID=password in one file. Returns 0 if found and valid, -1 if not. */
static int wifi_creds_lookup_file(const char *path, const char *ssid,
                                  char *pass, size_t pass_sz)
{
    if (!path || !path[0] || !ssid || !ssid[0])
        return -1;
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    char line[256];
    int found = -1;
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = '\0';
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p || *p == '#')
            continue;
        char *eq = strchr(p, '=');
        if (!eq)
            continue;
        *eq = '\0';
        const char *pw = eq + 1;
        if (strcmp(p, ssid) != 0)
            continue;
        if (strlen(pw) >= pass_sz || !wifi_creds_safe(pw))
            continue;
        snprintf(pass, pass_sz, "%s", pw);
        found = 0;
        break;
    }
    fclose(f);
    return found;
}

/* Check /usr/data/player/wifi.txt first, then fall back to microSD wifi.txt. */
static int wifi_creds_lookup(const char *ssid, char *pass, size_t pass_sz)
{
    if (wifi_creds_lookup_file(s_user_creds_path, ssid, pass, pass_sz) == 0)
        return 0;
    return wifi_creds_lookup_file(s_creds_path, ssid, pass, pass_sz);
}

/* Save or update SSID=password in s_user_creds_path atomically. */
static int wifi_creds_save(const char *ssid, const char *pass)
{
    if (!ssid || !ssid[0] || !pass || !s_user_creds_path[0])
        return -1;
    if (strchr(ssid, '=') || strchr(ssid, '\n') || strchr(ssid, '\r'))
        return -1;
    if (!wifi_creds_safe(pass))
        return -1;

    char dir[128];
    snprintf(dir, sizeof dir, "%s", s_user_creds_path);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) {
        *slash = '\0';
        mkdir(dir, 0755);
    }

    char tmp[144];
    snprintf(tmp, sizeof tmp, "%s.tmp", s_user_creds_path);
    FILE *out = fopen(tmp, "w");
    if (!out)
        return -1;

    int ok = 1;
    FILE *in = fopen(s_user_creds_path, "r");
    if (in) {
        char line[256];
        while (fgets(line, sizeof line, in)) {
            char copy[256];
            snprintf(copy, sizeof copy, "%s", line);
            size_t n = strlen(copy);
            while (n > 0 && (copy[n - 1] == '\n' || copy[n - 1] == '\r'))
                copy[--n] = '\0';
            char *p = copy;
            while (*p == ' ' || *p == '\t')
                p++;
            char *eq = (*p && *p != '#') ? strchr(p, '=') : NULL;
            if (eq) {
                *eq = '\0';
                if (strcmp(p, ssid) == 0)
                    continue;
            }
            if (fputs(line, out) < 0) {
                ok = 0;
                break;
            }
            size_t len = strlen(line);
            if (len == 0 || line[len - 1] != '\n') {
                if (fputc('\n', out) == EOF) {
                    ok = 0;
                    break;
                }
            }
        }
        fclose(in);
    }

    if (ok && fprintf(out, "%s=%s\n", ssid, pass) < 0)
        ok = 0;
    if (fclose(out) != 0)
        ok = 0;
    if (!ok || rename(tmp, s_user_creds_path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

static void detail_open(int idx)
{
    if (idx < 0 || idx >= s_nap)
        return;
    s_detail = idx;
    s_scr = WS_DETAIL;
    set_msg("");
    wifi_read_bss(s_aps[idx].bssid);
}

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

static int wifi_has_creds(void)
{
    return (s_user_creds_path[0] && access(s_user_creds_path, R_OK) == 0) ||
           (s_creds_path[0] && access(s_creds_path, R_OK) == 0);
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
        s_bg_active = 0;
        s_bg_joining = 0;
        return;
    }
    s_join_pending = 1;
    if (s_bg_active)
        s_bg_joining = 1;
    else
        s_scr = WS_JOIN;
    set_msg("");
}

static void join_finish(int ok)
{
    int was_bg = s_bg_active;
    s_bg_active = 0;
    s_bg_joining = 0;
    if (ok) {
        wifi_creds_save(s_target, is_open(s_target_sec) ? "" : s_pass);
        snprintf(s_link, sizeof s_link, "%s", s_target);
        char m[64];
        snprintf(m, sizeof m, "Joined %s", s_target);
        set_msg(m);
        s_net_id = -1;
        s_scr = WS_LIST;
        if (!was_bg)
            wifi_start_scan();
    } else {
        wifi_join_undo();
        char m[64];
        snprintf(m, sizeof m, "No link to %s", s_target);
        set_msg(m);
        s_scr = WS_LIST;
    }
}

static void join_with_creds(int idx, const char *pass)
{
    s_cur = idx;
    snprintf(s_target, sizeof s_target, "%s", s_aps[idx].ssid);
    snprintf(s_target_sec, sizeof s_target_sec, "%s", s_aps[idx].sec);
    snprintf(s_pass, sizeof s_pass, "%s", pass);
    s_pass_len = (int)strlen(s_pass);
    join_go();
}

static void wifi_try_auto_join(void)
{
    if (!s_auto_join || s_link[0] || s_scr != WS_LIST)
        return;
    s_auto_join = 0;
    for (int i = 0; i < s_nap; i++) {
        if (!s_aps[i].ssid[0] || !sec_known(s_aps[i].sec))
            continue;
        char pass[WIFI_PASS_MAX + 1];
        if (wifi_creds_lookup(s_aps[i].ssid, pass, sizeof pass) != 0)
            continue;
        if (!is_open(s_aps[i].sec) && strlen(pass) < WIFI_PASS_MIN)
            continue;
        join_with_creds(i, pass);
        return;
    }
    s_bg_active = 0;
    s_bg_joining = 0;
}

void wifi_init(void)
{
    if (!wifi_has_creds())
        return;
    wifi_ensure_up();
    wifi_read_link();
    if (s_link[0])
        return;
    s_scr = WS_LIST;
    s_nap = 0;
    s_cur = 0;
    s_auto_join = 1;
    s_bg_active = 1;
    s_bg_joining = 0;
    wifi_start_scan();
}

void wifi_off(void)
{
    wifi_down();
    s_scanning = s_scan_pending = s_join_pending = 0;
    s_auto_join = s_bg_active = s_bg_joining = 0;
    s_link[0] = '\0';
    s_net_id = -1;
    s_scr = WS_LIST;
}

int wifi_radio_on(void)
{
    return wifi_up();
}

int wifi_bg_active(void)
{
    return s_bg_active;
}

void wifi_open(void)
{
    if (s_bg_joining) {
        s_bg_active = 0;
        s_bg_joining = 0;
        s_scr = WS_JOIN;
        return;
    }
    s_bg_active = 0;
    s_bg_joining = 0;
    s_radar_standalone = 0;
    s_scr = WS_LIST;
    s_nap = 0;
    s_cur = 0;
    set_msg("");
    wifi_ensure_up();
    wifi_read_link();
    s_auto_join = (s_link[0] == '\0');
    wifi_start_scan();
}

void wifi_open_radar(void)
{
    s_bg_active = 0;
    s_bg_joining = 0;
    s_radar_standalone = 1;
    if (s_scr != WS_RADAR)
        s_radar_ch = 0;
    s_scr = WS_RADAR;
    set_msg("");
#ifdef PLAYER_DEVICE
    wifi_ensure_up();
    if (s_nap == 0 && !s_scanning)
        wifi_start_scan();
#endif
}

void wifi_trigger_scan(void)
{
    if (!s_scanning)
        wifi_start_scan();
    set_msg("Scanning 2.4/5 GHz...");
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
        } else if (a == ACT_PLAY_HOLD) {
            if (s_cur < s_nap)
                detail_open(s_cur);
        } else if (a == ACT_PLAYPAUSE) {
            if (s_cur == s_nap) {
                if (!s_scanning) wifi_start_scan();
            } else if (!s_aps[s_cur].ssid[0]) {
                detail_open(s_cur);
            } else if (!sec_known(s_aps[s_cur].sec)) {
                set_msg("WEP networks are not supported");
            } else if (s_link[0] && strcmp(s_aps[s_cur].ssid, s_link) == 0) {
                set_msg("Already joined");
            } else if (is_open(s_aps[s_cur].sec)) {
                join_begin();
                join_go();
            } else if (wifi_creds_lookup(s_aps[s_cur].ssid, s_pass, sizeof s_pass) == 0 &&
                       strlen(s_pass) >= WIFI_PASS_MIN) {
                join_with_creds(s_cur, s_pass);
            } else {
                join_begin();
            }
        } else if (a == ACT_VOL_UP) {
            s_radar_standalone = 0;
            s_radar_ch = 0;
            s_scr = WS_RADAR;
            set_msg("");
        } else if (a == ACT_BACK) {
            return 1;
        }
        return 0;
    }

    if (s_scr == WS_RADAR) {
        if (a == ACT_NEXT) {
            s_radar_ch = (s_radar_ch + 1) % 14;
            set_msg("");
        } else if (a == ACT_PREV) {
            s_radar_ch = (s_radar_ch + 13) % 14;
            set_msg("");
        } else if (a == ACT_PLAYPAUSE) {
            int n = wifi_export_bssid_csv(NULL, 0);
            if (n >= 0) {
                char m[64];
                snprintf(m, sizeof m, "Logged %d APs -> wifi_bssids.csv", n);
                set_msg(m);
            } else {
                set_msg("CSV log write failed");
            }
        } else if (a == ACT_VOL_UP) {
            wifi_trigger_scan();
        } else if (a == ACT_BACK) {
            set_msg("");
            if (s_radar_standalone)
                return 1;
            s_scr = WS_LIST;
        }
        return 0;
    }

    if (s_scr == WS_DETAIL) {
        if (a == ACT_NEXT && s_nap > 0) {
            detail_open((s_detail + 1) % s_nap);
        } else if (a == ACT_PREV && s_nap > 0) {
            detail_open((s_detail + s_nap - 1) % s_nap);
        } else if (a == ACT_PLAYPAUSE) {
            detail_open(s_detail);
        } else if (a == ACT_BACK || a == ACT_PLAY_HOLD) {
            s_cur = s_detail;
            s_scr = WS_LIST;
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
        wifi_try_auto_join();
        return 1;
    }

    if (s_scr == WS_JOIN || s_bg_joining) {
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
    if (s_scr == WS_JOIN || s_bg_joining)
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
    case WS_PASS:   return "wifi:pass";
    case WS_JOIN:   return "wifi:connect";
    case WS_DETAIL: return "wifi:detail";
    case WS_RADAR:  return "wifi:radar";
    default:        return "wifi";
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
    case WS_JOIN:   return s_target;
    case WS_DETAIL: return (s_detail >= 0 && s_detail < s_nap) ? wifi_ap_label(&s_aps[s_detail]) : "";
    case WS_RADAR: {
        static char rbuf[16];
        if (s_radar_ch > 0)
            snprintf(rbuf, sizeof rbuf, "CH %d", s_radar_ch);
        else
            snprintf(rbuf, sizeof rbuf, "ALL 1-13");
        return rbuf;
    }
    default:
        return s_cur == s_nap ? "Scan again" : wifi_ap_label(&s_aps[s_cur]);
    }
}

void wifi_test_add_ap(const char *ssid, const char *sec, int rssi)
{
    char bssid[18];
    snprintf(bssid, sizeof bssid, "00:11:22:33:44:%02x", s_nap & 0xff);
    wifi_test_add_ap_ex(ssid, bssid, 2412, sec, rssi, sec);
}

void wifi_test_add_ap_ex(const char *ssid, const char *bssid, int freq,
                         const char *sec, int rssi, const char *flags)
{
    if (s_nap >= WIFI_MAX_APS)
        return;
    int idx = s_nap++;
    wifi_ap_t *ap = &s_aps[idx];
    snprintf(ap->ssid, sizeof ap->ssid, "%.32s", ssid ? ssid : "");
    snprintf(ap->bssid, sizeof ap->bssid, "%.17s", bssid ? bssid : "00:00:00:00:00:00");
    ap->freq = freq > 0 ? freq : 2412;
    ap->rssi = rssi;
    snprintf(ap->sec, sizeof ap->sec, "%.7s", (sec && sec[0]) ? sec : "OPEN");
    snprintf(ap->flags, sizeof ap->flags, "%.63s", (flags && flags[0]) ? flags : ap->sec);
}

void wifi_test_clear_aps(void)
{
    s_nap = 0;
    s_cur = 0;
}

void wifi_test_set_join_ok(int ok)
{
#ifndef PLAYER_DEVICE
    s_test_join_ok = ok;
#else
    (void)ok;
#endif
}

static void draw_list(void)
{
    char badge[16];
    snprintf(badge, sizeof badge, "%s", s_scanning ? "SCANNING" : (s_nap ? "LIVE" : "IDLE"));
    draw_reload_header("WI-FI", badge, s_scanning ? C_GOLD : (s_nap ? C_CYAN : C_MUTED));

    int list_y = HDR_H + 4;
    if (!s_nap) {
        gfx_rect(12, HDR_H + 12, W - 24, 52, C_SURF);
        ui_outline(12, HDR_H + 12, W - 24, 52, C_BORDER);
        gfx_rect(12, HDR_H + 12, 34, 2, C_BLUE);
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
        int y = list_y + row * 46;        /* ROW_H in ui.c */
        int sel = i == s_cur;
        if (sel)
            ui_focus_bar(0, y, W, 45);
        else
            gfx_rect(12, y + 45, W - 24, 1, C_HAIR);

        if (i == s_nap) {
            if (sel)
                text_mid_bold(&font_g11, 12, y, 46, "Scan again", C_ON, 190);
            else
                text_mid(&font_g11b, 12, y, 46, "Scan again", C_SOFT, 190);
            continue;
        }
        int joined = s_aps[i].ssid[0] && s_link[0] && strcmp(s_aps[i].ssid, s_link) == 0;
        const char *label = wifi_ap_label(&s_aps[i]);
        if (sel)
            text_mid_bold(&font_g11, 12, y + 6, 17, label, C_ON, 124);
        else
            text_mid(&font_g11b, 12, y + 6, 17, label, C_SOFT, 124);

        char info[48];
        int ch = wifi_freq_ch(s_aps[i].freq);
        if (joined)
            snprintf(info, sizeof info, "JOINED · CH %d · %s", ch, s_aps[i].sec);
        else
            snprintf(info, sizeof info, "CH %d · %s", ch, s_aps[i].sec);
        uint32_t info_c = sel ? (joined ? C_ON_ACC : C_ON_SOFT) : (joined ? C_CYAN : C_DIM);
        text_mid(&font_g9, 12, y + 25, 14, info, info_c, 118);

        int bar_x = W - 70;
        int dbm_rx = W - 12;
        ui_signal_bars(bar_x, y + 18, s_aps[i].rssi, sel);
        char dbm[16];
        snprintf(dbm, sizeof dbm, "%d dBm", s_aps[i].rssi);
        text_mid_right(&font_g7, dbm_rx, y + 7, 32, dbm, sel ? C_ON_SOFT : C_MUTED);
    }

    /* Sharp 90-degree hairline-framed BSSID details panel. */
    gfx_rect(12, 228, W - 24, 60, C_SURF);
    ui_outline(12, 228, W - 24, 60, C_BORDER);
    gfx_rect(12, 228, 34, 2, C_BLUE);
    if (s_cur < s_nap) {
        char b1[64], b2[80], sum[40];
        wifi_flags_summary(s_aps[s_cur].flags, sum, sizeof sum);
        snprintf(b1, sizeof b1, "BSSID %s", s_aps[s_cur].bssid);
        snprintf(b2, sizeof b2, "CH %d · %s · %d APs",
                 wifi_freq_ch(s_aps[s_cur].freq),
                 sum[0] ? sum : s_aps[s_cur].sec,
                 s_nap);
        text_mid(&font_g9, 22, 232, 16, b1, C_FG, 196);
        text_mid(&font_g7, 22, 250, 14, b2, C_MUTED, 196);
    }
    if (s_msg[0])
        text_mid(&font_g7, 22, 268, 14, s_msg, C_GOLD, 196);
    else
        text_mid(&font_g7, 22, 268, 14, s_link[0] ? s_link : "Not joined",
                 s_link[0] ? C_CYAN : C_DIM, 196);

    draw_footer_hint(s_cur == s_nap ? "PLAY: SCAN" : "PLAY: JOIN · HOLD: DETAIL", "BACK");
}

static void draw_pass(void)
{
    draw_reload_header("JOIN", "PASSWORD", C_CYAN);
    text_mid(&font_g9, 12, HDR_H + 6, 16, s_target, C_FG, 212);

    /* Crisp sharp-cornered masked entry field with ice-cyan caret. */
    gfx_rect(12, 62, W - 24, 30, C_SURF);
    ui_outline(12, 62, W - 24, 30, C_BORDER);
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
            text_mid_center(lab[1] ? &font_g9 : &font_g11b, x, 30, 116, 58, lab, C_ON_BLUE);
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
    text_mid(&font_g9, 12, 194, 16, what, C_FG, 212);

    if (s_msg[0])
        text_mid(&font_g7, 12, 222, 14, s_msg, C_GOLD, 212);
    text_mid(&font_g7, 12, 250, 14, "Prev / Next: step reel · Play: add", C_DIM, 212);
    text_mid(&font_g7, 12, 266, 14, "Step to OK and press Play to join", C_DIM, 212);

    draw_footer_hint("PREV / NEXT · PLAY: ADD", "BACK");
}

static void draw_join(void)
{
    draw_reload_header("JOIN", "WAIT", C_GOLD);
    ui_slant_bar(14, 78, 42, 4, C_BLUE);
    ui_slant_bar(58, 78, 10, 4, C_ACCENT);
    text_mid_bold(&font_g11, 12, 96, 18, "Connecting...", C_FG, 212);
    text_mid(&font_g9, 12, 122, 16, s_target, C_MUTED, 212);
    text_mid(&font_g7, 12, 148, 14, "wpa_supplicant on wlan0", C_DIM, 212);
    text_mid(&font_g7, 12, 166, 14, "Gives up after 20 s", C_DIM, 212);
    draw_footer_hint("", "BACK: CANCEL");
}

static void draw_detail(void)
{
    if (s_detail < 0 || s_detail >= s_nap) {
        s_scr = WS_LIST;
        draw_list();
        return;
    }
    const wifi_ap_t *ap = &s_aps[s_detail];
    int ch = wifi_freq_ch(ap->freq);
    char badge[16];
    snprintf(badge, sizeof badge, "CH %d", ch);
    draw_reload_header("AP DETAIL", badge, ap->ssid[0] ? C_CYAN : C_GOLD);

    gfx_rect(12, HDR_H + 8, W - 24, 244, C_SURF);
    ui_outline(12, HDR_H + 8, W - 24, 244, C_BORDER);
    gfx_rect(12, HDR_H + 8, 34, 2, C_BLUE);

    const char *name = ap->ssid[0] ? ap->ssid : "<hidden SSID>";
    text_mid_bold(&font_g11, 22, HDR_H + 16, 18, name, ap->ssid[0] ? C_FG : C_GOLD, 196);

    char line[96];
    snprintf(line, sizeof line, "BSSID %s", ap->bssid);
    text_mid(&font_g9, 22, HDR_H + 40, 16, line, C_SOFT, 196);

    ui_signal_bars(22, HDR_H + 66, ap->rssi, 1);
    if (s_bss.loaded && s_bss.has_noise)
        snprintf(line, sizeof line, "%d dBm · Noise %d · SNR %d", ap->rssi, s_bss.noise, s_bss.snr);
    else
        snprintf(line, sizeof line, "%d dBm · %s · %d MHz",
                 ap->rssi, ap->freq >= 5000 ? "5 GHz" : "2.4 GHz", ap->freq);
    text_mid(&font_g7, 48, HDR_H + 62, 14, line, C_CYAN, 170);

    char sum[48];
    const char *raw_flags = (s_bss.loaded && s_bss.flags[0]) ? s_bss.flags : ap->flags;
    wifi_flags_summary(raw_flags, sum, sizeof sum);
    snprintf(line, sizeof line, "Sec: %s%s%s", ap->sec, sum[0] ? " · " : "", sum);
    text_mid(&font_g7, 22, HDR_H + 88, 14, line, C_FG, 196);

    text_mid(&font_g7, 22, HDR_H + 110, 14, "Flags:", C_DIM, 196);
    text_mid(&font_g7, 22, HDR_H + 126, 14, raw_flags[0] ? raw_flags : "-", C_MUTED, 196);

    if (s_bss.loaded) {
        snprintf(line, sizeof line, "Beacon %d ms · Age %d s", s_bss.beacon_int, s_bss.age);
        text_mid(&font_g7, 22, HDR_H + 152, 14, line, C_SOFT, 196);
        if (s_bss.caps[0] || s_bss.est_mbps > 0) {
            snprintf(line, sizeof line, "Cap %s%s%d Mbps",
                     s_bss.caps[0] ? s_bss.caps : "-",
                     s_bss.est_mbps > 0 ? " · Est " : "",
                     s_bss.est_mbps > 0 ? s_bss.est_mbps : 0);
            if (s_bss.est_mbps <= 0)
                snprintf(line, sizeof line, "Cap %s", s_bss.caps[0] ? s_bss.caps : "-");
            text_mid(&font_g7, 22, HDR_H + 170, 14, line, C_MUTED, 196);
        }
        if (s_bss.tsf[0]) {
            snprintf(line, sizeof line, "TSF %s", s_bss.tsf);
            text_mid(&font_g7, 22, HDR_H + 188, 14, line, C_DIM, 196);
        }
    } else {
        text_mid(&font_g7, 22, HDR_H + 152, 14, "No extra bss details from wpa_cli", C_DIM, 196);
    }

    snprintf(line, sizeof line, "AP %d of %d", s_detail + 1, s_nap);
    text_mid(&font_g7, 22, HDR_H + 224, 14, line, C_DIM, 196);

    draw_footer_hint("PREV / NEXT · PLAY: REFRESH", "BACK");
}

static void draw_radar(void)
{
    wifi_radar_stats_t st;
    wifi_compute_radar(&st);

    char badge[20];
    if (s_scanning)
        snprintf(badge, sizeof badge, "SCANNING");
    else
        snprintf(badge, sizeof badge, "BEST CH %d", st.best_ch);
    draw_reload_header("WI-FI RADAR", badge, s_scanning ? C_CYAN : C_GOLD);

    /* 2.4 GHz 13-channel overlap congestion graph card */
    gfx_rect(12, HDR_H + 6, W - 24, 118, C_SURF);
    ui_outline(12, HDR_H + 6, W - 24, 118, C_BORDER);

    text_mid(&font_g7, 18, HDR_H + 12, 12, "2.4 GHz CONGESTION", C_SOFT, 146);
    char ch_tag[16];
    if (s_radar_ch > 0)
        snprintf(ch_tag, sizeof ch_tag, "CH %d", s_radar_ch);
    else
        snprintf(ch_tag, sizeof ch_tag, "CH 1-13");
    text_mid_right(&font_g7, W - 18, HDR_H + 12, 12, ch_tag, s_radar_ch > 0 ? C_GOLD : C_MUTED);

    int scale = st.max_score > 10 ? st.max_score : 10;
    int base_y = HDR_H + 104;
    int max_h = 66;
    gfx_rect(18, base_y, W - 36, 1, C_HAIR);

    for (int ch = 1; ch <= 13; ch++) {
        int bx = 20 + (ch - 1) * 15;
        int sc = st.ch_score[ch];
        int bh = sc > 0 ? (sc * max_h + scale / 2) / scale : 2;
        if (bh < 3 && sc > 0) bh = 3;
        if (bh > max_h) bh = max_h;

        uint32_t col = C_HAIR;
        if (sc > 0) {
            if (sc >= 14 || (st.max_score > 0 && sc * 10 >= st.max_score * 7))
                col = C_WARN;
            else
                col = C_CYAN;
        }
        int sel = (ch == s_radar_ch);
        if (sel) {
            gfx_rect(bx - 1, base_y - max_h - 2, 13, max_h + 2, C_TRACK);
            ui_outline(bx - 1, base_y - max_h - 2, 13, max_h + 2, C_GOLD);
        }
        gfx_rect(bx, base_y - bh, 11, bh, col);
        if (ch == st.best_ch)
            gfx_rect(bx + 2, base_y + 2, 7, 2, C_GOLD);

        /* Primary non-overlapping markers (1, 6, 11, 13) or selected channel */
        if (ch == 1 || ch == 6 || ch == 11 || ch == 13 || sel) {
            char cl[4];
            snprintf(cl, sizeof cl, "%d", ch);
            text_mid_center(&font_g7, bx - 2, 15, base_y + 5, 11, cl,
                            sel ? C_GOLD : (ch == st.best_ch ? C_CYAN : C_DIM));
        }
    }

    /* Security & 5 GHz breakdown strip */
    gfx_rect(12, HDR_H + 130, W - 24, 34, C_SURF);
    ui_outline(12, HDR_H + 130, W - 24, 34, C_BORDER);
    char sec1[64], sec2[48];
    snprintf(sec1, sizeof sec1, "OPEN %d · WPA2 %d · WPA3 %d",
             st.n_open, st.n_wpa2 + st.n_wpa, st.n_wpa3);
    snprintf(sec2, sizeof sec2, "2.4G %d · 5G %d · %d APs",
             st.n_24g, st.n_5g, st.n_total);
    text_mid(&font_g7, 18, HDR_H + 134, 12, sec1, C_FG, 204);
    text_mid(&font_g7, 18, HDR_H + 148, 12, sec2, C_MUTED, 204);

    /* Channel inspector + Passive Watchlist + BSSID CSV summary card */
    wifi_alert_t alerts[WIFI_MAX_ALERTS];
    int n_alerts = wifi_compute_watchlist(alerts, WIFI_MAX_ALERTS);

    gfx_rect(12, HDR_H + 170, W - 24, 82, C_SURF);
    ui_outline(12, HDR_H + 170, W - 24, 82, n_alerts > 0 ? C_GOLD : C_BORDER);

    /* Find strongest AP on selected channel (or overall when s_radar_ch == 0) */
    const wifi_ap_t *top = NULL;
    for (int i = 0; i < s_nap; i++) {
        int ch = wifi_freq_ch(s_aps[i].freq);
        if (s_radar_ch > 0 && ch != s_radar_ch)
            continue;
        if (!top || s_aps[i].rssi > top->rssi)
            top = &s_aps[i];
    }

    char line1[64], line2[72], line3[64];
    if (s_radar_ch > 0) {
        snprintf(line1, sizeof line1, "CH %d · %d APs · Load %d",
                 s_radar_ch, st.ch_count[s_radar_ch], st.ch_score[s_radar_ch]);
    } else {
        snprintf(line1, sizeof line1, "Cleanest: CH %d (load %d)",
                 st.best_ch, st.ch_score[st.best_ch]);
    }
    text_mid_bold(&font_g11, 18, HDR_H + 175, 15, line1, C_FG, 204);

    if (top) {
        snprintf(line2, sizeof line2, "%.18s · %d dBm · %s",
                 wifi_ap_label(top), top->rssi, top->sec);
    } else {
        snprintf(line2, sizeof line2, "Clear channel — no APs centered here");
    }
    text_mid(&font_g7, 18, HDR_H + 194, 13, line2, C_CYAN, 204);

    if (n_alerts > 0) {
        snprintf(line3, sizeof line3, "WATCH %d: %s · %.14s",
                 n_alerts, wifi_alert_type_label(alerts[0].type), alerts[0].ssid);
        text_mid(&font_g7, 18, HDR_H + 211, 13, line3,
                 alerts[0].type == WIFI_ALERT_EVIL_TWIN ? C_WARN : C_GOLD, 204);
    } else {
        snprintf(line3, sizeof line3, "WATCH: 0 alerts · CSV #%d", s_csv_exports);
        text_mid(&font_g7, 18, HDR_H + 211, 13, line3, C_MUTED, 204);
    }

    if (s_msg[0])
        text_mid(&font_g7, 18, HDR_H + 229, 14, s_msg, C_GOLD, 204);
    else
        text_mid(&font_g7, 18, HDR_H + 229, 14, "PLAY: Log BSSID CSV · VOL+: Rescan", C_DIM, 204);

    draw_footer_hint("PREV/NEXT: CH · PLAY: CSV", "BACK");
}

void wifi_draw(void)
{
    gfx_clear(C_BG);
    switch (s_scr) {
    case WS_PASS:   draw_pass(); break;
    case WS_JOIN:   draw_join(); break;
    case WS_DETAIL: draw_detail(); break;
    case WS_RADAR:  draw_radar(); break;
    default:        draw_list(); break;
    }
}
