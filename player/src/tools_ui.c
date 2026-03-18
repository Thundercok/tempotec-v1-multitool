/*
 * tools_ui.c — Multitool screens for TempoTec V1 (240x320 Reload UI).
 *
 * Real hardware paths only:
 *   - Wi-Fi: brings wlan0 up, starts wpa_supplicant if needed, and lists live scan
 *     results via wpa_cli.
 *   - HW probe: reads dual CS43131 registers over I2C (read-only) and /proc/meminfo.
 */
#include "tools_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "font_data.h"
#include "gfx.h"
#include "v1_dac.h"
#include "v1_display.h"

#define W 240
#define H 320
#define HDR_H 34

/* Reload palette + hacker signal accents */
#define C_BG      RGB(0x05, 0x08, 0x11)
#define C_CAVITY  RGB(0x08, 0x0D, 0x1B)
#define C_SURF    RGB(0x0C, 0x14, 0x28)
#define C_SURFHI  RGB(0x13, 0x21, 0x42)
#define C_HAIR    RGB(0x1D, 0x2D, 0x52)
#define C_ACCENT  RGB(0x25, 0x63, 0xEB)
#define C_SECOND  RGB(0x38, 0xBD, 0xF8)
#define C_HOT     RGB(0xFA, 0xCC, 0x15)
#define C_OK      RGB(0x22, 0xC5, 0x5E)
#define C_WARN    RGB(0xF9, 0x73, 0x16)
#define C_FG      RGB(0xF4, 0xF7, 0xFC)
#define C_MUTED   RGB(0x98, 0xAE, 0xCB)
#define C_DIM     RGB(0x5C, 0x73, 0x96)

typedef enum {
    TSCR_MENU = 0,
    TSCR_WIFI,
    TSCR_HW
} tool_scr_t;

#define N_TOOLS 2
static const char *const k_tool_names[N_TOOLS] = {
    "Wi-Fi Recon",
    "HW / DAC Probe",
};
static const char *const k_tool_subs[N_TOOLS] = {
    "wlan0 · live scan",
    "CS43131 + ST7789",
};

static tool_scr_t s_scr = TSCR_MENU;
static int s_menu_cur = 0;
static long s_last_tick = 0;

/* Wi-Fi Recon state (live results from wpa_cli) */
#define WIFI_IFACE "wlan0"
#define WIFI_CTRL_SOCK "/var/run/wpa_supplicant/" WIFI_IFACE
#define WIFI_PAGE 5
#define WIFI_MAX_APS 16
typedef struct { char ssid[33]; char bssid[18]; int freq; int rssi; char sec[8]; } wifi_ap_t;
static wifi_ap_t s_aps[WIFI_MAX_APS];
static int s_nap = 0;
static int s_wifi_cur = 0;
static int s_wifi_scans = 0;
static int s_wifi_scanning = 0;
static int s_wifi_due_pending = 0; /* set on scan start; due time taken from the next tick */
static long s_wifi_scan_due_ms = 0;

/* HW / DAC / Display probe state */
static v1_dac_probe_t s_dac_probe;
static v1_display_stats_t s_disp_stats;
static unsigned long s_mem_total_kb = 56936;
static unsigned long s_mem_avail_kb = 27100;

static void text_at(const font_t *f, int x, int y, const char *s, uint32_t rgb, int max_w)
{
    gfx_text(f, x, y + f->ascent, s, rgb, max_w);
}

static void text_right(const font_t *f, int rx, int y, const char *s, uint32_t rgb)
{
    int tw = gfx_text_width(f, s);
    text_at(f, rx - tw, y, s, rgb, 0);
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
    text_at(&font_g7, 8, H - 15, left_hint, C_MUTED, 150);
    if (right_hint)
        text_right(&font_g7, W - 8, H - 15, right_hint, C_SECOND);
}

static void refresh_hw_probe(void)
{
    (void)v1_dac_probe_dual(&s_dac_probe);
    /* No DMA swap here: the back buffer is never drawn, so a swap would blank the live panel. */
    v1_display_get_stats(&s_disp_stats);

    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof line, f)) {
            unsigned long v = 0;
            if (sscanf(line, "MemTotal: %lu kB", &v) == 1) s_mem_total_kb = v;
            else if (sscanf(line, "MemAvailable: %lu kB", &v) == 1) s_mem_avail_kb = v;
        }
        fclose(f);
    }
}

/* Bring the radio up and start wpa_supplicant if the stock stack has not. */
static void wifi_ensure_up(void)
{
#ifdef PLAYER_DEVICE
    if (access(WIFI_CTRL_SOCK, F_OK) != 0) {
        (void)system("ip link set " WIFI_IFACE " up");
        (void)system("wpa_supplicant -B -i " WIFI_IFACE
                     " -c /etc/wpa_supplicant.conf -P /var/run/wpa.pid");
    }
#endif
}

static void wifi_start_scan(void)
{
    wifi_ensure_up();
#ifdef PLAYER_DEVICE
    (void)system("wpa_cli -i " WIFI_IFACE " scan >/dev/null 2>&1");
#endif
    s_wifi_scanning = 1;
    s_wifi_due_pending = 1;
    s_wifi_scans++;
}

#ifdef PLAYER_DEVICE
static const char *wifi_security(const char *flags)
{
    if (strstr(flags, "SAE")) return "WPA3";
    if (strstr(flags, "WPA2")) return "WPA2";
    if (strstr(flags, "WPA")) return "WPA";
    if (strstr(flags, "WEP")) return "WEP";
    return "OPEN";
}
#endif

/* Read `wpa_cli scan_results`: bssid, freq, signal, flags, ssid (tab-separated). */
static void wifi_read_results(void)
{
    s_nap = 0;
    s_wifi_cur = 0;
#ifdef PLAYER_DEVICE
    FILE *p = popen("wpa_cli -i " WIFI_IFACE " scan_results 2>/dev/null", "r");
    if (!p)
        return;
    char line[256];
    int first = 1;
    while (fgets(line, sizeof line, p) && s_nap < WIFI_MAX_APS) {
        if (first) { first = 0; continue; } /* header row */
        line[strcspn(line, "\r\n")] = '\0';
        char *f[5];
        int nf = 0;
        char *p = line;
        f[nf++] = p;
        while (nf < 5) {
            char *tab = strchr(p, '\t');
            if (!tab) break;
            *tab = '\0';
            p = tab + 1;
            f[nf++] = p;
        }
        if (nf < 5)
            continue;
        wifi_ap_t *ap = &s_aps[s_nap];
        snprintf(ap->bssid, sizeof ap->bssid, "%s", f[0]);
        ap->freq = atoi(f[1]);
        ap->rssi = atoi(f[2]);
        snprintf(ap->sec, sizeof ap->sec, "%s", wifi_security(f[3]));
        snprintf(ap->ssid, sizeof ap->ssid, "%s", f[4][0] ? f[4] : "<hidden>");
        s_nap++;
    }
    pclose(p);
#endif
}

static int wifi_channel(int freq)
{
    if (freq == 2484) return 14;
    if (freq >= 2412 && freq < 2484) return (freq - 2407) / 5;
    if (freq >= 5000) return (freq - 5000) / 5;
    return 0;
}

void tools_open(void)
{
    s_scr = TSCR_MENU;
    refresh_hw_probe();
}

const char *tools_screen_name(void)
{
    switch (s_scr) {
    case TSCR_WIFI: return "tools:wifi";
    case TSCR_HW:   return "tools:hw";
    default:        return "tools";
    }
}

const char *tools_cursor_name(void)
{
    switch (s_scr) {
    case TSCR_MENU: return k_tool_names[s_menu_cur];
    case TSCR_WIFI: return s_nap ? s_aps[s_wifi_cur].ssid : "No networks";
    case TSCR_HW:   return "CS43131 + ST7789";
    default:        return "tools";
    }
}

int tools_action(action_t a)
{
    if (s_scr == TSCR_MENU) {
        if (a == ACT_NEXT) {
            s_menu_cur = (s_menu_cur + 1) % N_TOOLS;
        } else if (a == ACT_PREV) {
            s_menu_cur = (s_menu_cur + N_TOOLS - 1) % N_TOOLS;
        } else if (a == ACT_PLAYPAUSE) {
            s_scr = (tool_scr_t)(TSCR_WIFI + s_menu_cur);
            if (s_scr == TSCR_HW) refresh_hw_probe();
            else if (s_scr == TSCR_WIFI) wifi_start_scan();
        } else if (a == ACT_BACK) {
            return 1; /* Back to Home */
        }
        return 0;
    }

    if (a == ACT_BACK) {
        s_wifi_scanning = 0;
        s_scr = TSCR_MENU;
        return 0;
    }

    switch (s_scr) {
    case TSCR_WIFI:
        if (a == ACT_NEXT && s_nap) {
            s_wifi_cur = (s_wifi_cur + 1) % s_nap;
        } else if (a == ACT_PREV && s_nap) {
            s_wifi_cur = (s_wifi_cur + s_nap - 1) % s_nap;
        } else if (a == ACT_PLAYPAUSE && !s_wifi_scanning) {
            wifi_start_scan();
        }
        break;

    case TSCR_HW:
        if (a == ACT_PLAYPAUSE || a == ACT_NEXT) {
            refresh_hw_probe();
        }
        break;

    default:
        break;
    }
    return 0;
}

int tools_tick(long now_ms)
{
    if (now_ms - s_last_tick < 90)
        return 0;
    s_last_tick = now_ms;

    if (s_wifi_due_pending) {
        s_wifi_due_pending = 0;
        s_wifi_scan_due_ms = now_ms + 4000; /* a scan takes a few seconds */
    }
    if (s_wifi_scanning && now_ms >= s_wifi_scan_due_ms) {
        s_wifi_scanning = 0;
        wifi_read_results();
        return 1;
    }
    return 0;
}

int tools_wait_ms(void)
{
    return s_wifi_scanning ? 90 : 250;
}

static void draw_menu(void)
{
    draw_ribbon_header("MULTITOOL", "LINK V1", C_OK);
    for (int i = 0; i < N_TOOLS; i++) {
        int y = HDR_H + 6 + i * 42;
        int sel = (i == s_menu_cur);
        gfx_rect(8, y, W - 16, 38, sel ? C_SURFHI : C_SURF);
        if (sel) {
            gfx_rect(8, y, 3, 38, C_HOT);
            gfx_rect(8, y, W - 16, 1, C_SECOND);
            gfx_rect(8, y + 37, W - 16, 1, C_SECOND);
        }
        text_at(&font_g11b, 18, y + 4, k_tool_names[i], sel ? C_FG : C_MUTED, 140);
        text_at(&font_g9, 18, y + 21, k_tool_subs[i], sel ? C_SECOND : C_DIM, 200);
        char idx[8];
        snprintf(idx, sizeof idx, "0%d", i + 1);
        text_right(&font_g7, W - 16, y + 8, idx, sel ? C_HOT : C_DIM);
    }
    draw_footer_hint("PLAY: OPEN TOOL", "BACK: HOME");
}

static void draw_wifi(void)
{
    char badge[16];
    snprintf(badge, sizeof badge, "%s", s_wifi_scanning ? "SCANNING" : (s_nap ? "LIVE" : "IDLE"));
    draw_ribbon_header("WI-FI RECON", badge, s_wifi_scanning ? C_HOT : C_OK);

    if (!s_nap) {
        gfx_rect(8, HDR_H + 6, W - 16, 60, C_SURF);
        text_at(&font_g11, 18, HDR_H + 16,
                s_wifi_scanning ? "Scanning..." : "No networks found", C_FG, 200);
        text_at(&font_g7, 18, HDR_H + 40, "PLAY: scan again", C_DIM, 200);
    }

    int page = (s_wifi_cur / WIFI_PAGE) * WIFI_PAGE;
    for (int row = 0; row < WIFI_PAGE && page + row < s_nap; row++) {
        int i = page + row;
        int y = HDR_H + 6 + row * 36;
        int sel = (i == s_wifi_cur);
        gfx_rect(8, y, W - 16, 32, sel ? C_SURFHI : C_SURF);
        if (sel) gfx_rect(8, y, 3, 32, C_SECOND);
        text_at(&font_g9, 16, y + 4, s_aps[i].ssid, sel ? C_FG : C_MUTED, 140);
        char info[48];
        snprintf(info, sizeof info, "CH %d · %s", wifi_channel(s_aps[i].freq), s_aps[i].sec);
        text_at(&font_g7, 16, y + 19, info,
                strcmp(s_aps[i].sec, "OPEN") == 0 ? C_HOT : C_DIM, 130);
        char dbm[16];
        snprintf(dbm, sizeof dbm, "%d dBm", s_aps[i].rssi);
        text_right(&font_g7, W - 14, y + 11, dbm,
                   s_aps[i].rssi > -55 ? C_OK : C_SECOND);
    }

    /* Selected AP details box */
    gfx_rect(8, 224, W - 16, 66, C_CAVITY);
    if (s_nap) {
        char b1[64], b2[64];
        snprintf(b1, sizeof b1, "BSSID: %s", s_aps[s_wifi_cur].bssid);
        snprintf(b2, sizeof b2, "Found %d · Scans: %d", s_nap, s_wifi_scans);
        text_at(&font_g9, 14, 234, b1, C_FG, 212);
        text_at(&font_g7, 14, 256, b2, C_MUTED, 212);
    }
    text_at(&font_g7, 14, 270, "Live scan via wpa_cli (wlan0)", C_OK, 212);

    draw_footer_hint("UP/DN: PICK · PLAY: SCAN", "BACK");
}

static void draw_hw(void)
{
    draw_ribbon_header("HW / BUS PROBE", s_dac_probe.simulated ? "HOST SIM" : "LIVE V1",
                       s_dac_probe.simulated ? C_SECOND : C_OK);

    /* Dual CS43131 card (read-only) */
    gfx_rect(8, 42, W - 16, 94, C_SURF);
    gfx_rect(8, 42, 3, 94, C_OK);
    text_at(&font_g7, 16, 48, "DUAL CS43131 (/dev/i2c-3 READ-ONLY)", C_SECOND, 208);

    char l1[64], l2[64], l3[64];
    snprintf(l1, sizeof l1, "L 0x30: ID %02X%02X%02X  VOL 0x%02X",
             s_dac_probe.left.devid[0], s_dac_probe.left.devid[1],
             s_dac_probe.left.devid[2], s_dac_probe.left.pcm_vol_a);
    snprintf(l2, sizeof l2, "R 0x33: ID %02X%02X%02X  FILT 0x%02X",
             s_dac_probe.right.devid[0], s_dac_probe.right.devid[1],
             s_dac_probe.right.devid[2], s_dac_probe.right.pcm_filt);
    snprintf(l3, sizeof l3, "HP_CTRL 0x%02X · HP_STAT 0x%02X",
             s_dac_probe.left.hp_ctrl, s_dac_probe.left.hp_stat);
    text_at(&font_g9, 16, 66, l1, C_FG, 210);
    text_at(&font_g9, 16, 86, l2, C_FG, 210);
    text_at(&font_g9, 16, 108, l3, C_HOT, 210);

    /* ST7789 Double-Buffer DMA card */
    gfx_rect(8, 144, W - 16, 76, C_SURF);
    gfx_rect(8, 144, 3, 76, C_ACCENT);
    text_at(&font_g7, 16, 150, "ST7789 DOUBLE-BUF DMA DRIVER", C_SECOND, 208);
    char d1[64], d2[64];
    snprintf(d1, sizeof d1, "Buffers: F[%u]/B[%u] · Swaps: %u",
             (unsigned)s_disp_stats.front_idx, (unsigned)s_disp_stats.back_idx,
             (unsigned)s_disp_stats.swap_count);
    snprintf(d2, sizeof d2, "Last DMA: %u B in %u us",
             (unsigned)s_disp_stats.last_bytes, (unsigned)s_disp_stats.last_us);
    text_at(&font_g9, 16, 168, d1, C_FG, 210);
    text_at(&font_g9, 16, 190, d2, C_OK, 210);

    /* X1600 Linux RAM card */
    gfx_rect(8, 228, W - 16, 62, C_CAVITY);
    text_at(&font_g7, 16, 236, "INGENIC X1600 RAM (/proc/meminfo)", C_MUTED, 208);
    char m1[64];
    snprintf(m1, sizeof m1, "Avail: %lu MB / %lu MB",
             s_mem_avail_kb / 1024ul, s_mem_total_kb / 1024ul);
    text_at(&font_g11, 16, 254, m1, C_FG, 210);

    draw_footer_hint("PLAY: PROBE", "BACK");
}

void tools_draw(void)
{
    gfx_clear(C_BG);
    switch (s_scr) {
    case TSCR_WIFI: draw_wifi(); break;
    case TSCR_HW:   draw_hw(); break;
    default:        draw_menu(); break;
    }
}
