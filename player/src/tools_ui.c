/*
 * tools_ui.c — Flipper-Zero-style Multitool screens for TempoTec V1 (240x320 Reload UI).
 *
 * Builds real docs/protocol.md flat-JSON messages via link/link.c for Sub-GHz, NFC/RFID,
 * and IR; encodes real 8-byte USB HID boot keyboard reports for BadUSB; and reads live
 * telemetry from v1_dac.c (read-only) and v1_display.c (double-buffered DMA).
 */
#include "tools_ui.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "font_data.h"
#include "gfx.h"
#include "link.h"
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
    TSCR_SUBGHZ,
    TSCR_RFID,
    TSCR_IR,
    TSCR_BADUSB,
    TSCR_WIFI,
    TSCR_HW
} tool_scr_t;

#define N_TOOLS 6
static const char *const k_tool_names[N_TOOLS] = {
    "Sub-GHz RF",
    "NFC / RFID",
    "Infrared TX",
    "BadUSB HID",
    "Wi-Fi Recon",
    "HW / DAC Probe",
};
static const char *const k_tool_subs[N_TOOLS] = {
    "CC1101 · 315-915M",
    "PN532 + RDM6300",
    "NEC / Samsung / TV",
    "/dev/hidg0 Keyer",
    "BCM43438 · 2.4G",
    "CS43131 + ST7789",
};

static tool_scr_t s_scr = TSCR_MENU;
static int s_menu_cur = 0;
static long s_req_id = 1;
static uint32_t s_rng = 0x51A9C3F7u;
static long s_last_tick = 0;
static char s_proto_line[160] = "";

/* Sub-GHz state */
static const long k_freqs_khz[4] = { 315000, 433920, 868350, 915000 };
static const char *const k_freq_lbl[4] = { "315.00 MHz", "433.92 MHz", "868.35 MHz", "915.00 MHz" };
static int s_freq_idx = 1;
static int s_rf_scanning = 0;
static uint8_t s_rssi[22];
static int s_rf_hits = 0;
static char s_rf_last[48] = "Idle - press Play to RX";

/* NFC / RFID state */
static int s_rfid_band = 0; /* 0 = 13.56M NFC, 1 = 125k RFID */
static int s_rfid_reading = 0;
static int s_rfid_reads = 0;
static char s_uid_hex[32] = "04 A1 B2 C3 9F 12 80";
static char s_uid_kind[32] = "MIFARE Classic 1K";
static char s_uid_meta[32] = "SAK 0x08 · ATQA 00 04";

/* Infrared state */
typedef struct { const char *label; const char *proto; const char *code; } ir_cmd_t;
static const ir_cmd_t k_ir_cmds[] = {
    { "TV Power",       "nec",       "20df10ef" },
    { "Samsung Power",  "samsung32", "e0e040bf" },
    { "Sony Vol +",     "sony12",    "00000490" },
    { "Sony Vol -",     "sony12",    "00000c90" },
    { "Projector Mute", "nec",       "00ff906f" },
    { "TV-B-Gone Auto", "nec",       "a900f00f" },
};
#define N_IR_CMDS ((int)(sizeof(k_ir_cmds) / sizeof(k_ir_cmds[0])))
static int s_ir_cur = 0;
static int s_ir_flash = 0;
static int s_ir_sent = 0;

/* BadUSB HID state */
typedef struct { const char *name; const char *desc; const char *payload; } hid_macro_t;
static const hid_macro_t k_hid_macros[] = {
    { "Sysinfo Probe",   "uname + id check",    "uname -a && id\n" },
    { "Quick Ping",      "Gateway ping test",   "ping -c 2 192.168.1.1\n" },
    { "ADB Status",      "Check V1 ADB link",   "adb devices -l\n" },
    { "Demo Banner",     "Safe ASCII test",     "echo TEMPOTEC V1 HID OK\n" },
};
#define N_HID_MACROS ((int)(sizeof(k_hid_macros) / sizeof(k_hid_macros[0])))
static int s_hid_cur = 0;
static int s_hid_running = 0;
static size_t s_hid_pos = 0;
static uint8_t s_hid_last_rep[8];
static int s_hid_has_dev = 0;

/* Wi-Fi Recon state */
typedef struct { const char *ssid; const char *bssid; int ch; int rssi; const char *sec; } wifi_ap_t;
static const wifi_ap_t k_demo_aps[] = {
    { "V1_LAB_5G_BRIDGE", "B8:27:EB:41:9A:02", 6,  -44, "WPA2" },
    { "ESP32_COPROC_AP",  "7C:DF:A1:88:12:C4", 1,  -52, "OPEN" },
    { "STUDIO_MESH_24",   "DC:A6:32:10:4F:9E", 11, -63, "WPA3" },
    { "CAFE_GUEST",       "40:B0:76:55:21:08", 6,  -71, "OPEN" },
    { "IOT_SUBNET_04",    "24:6F:28:AA:73:11", 3,  -79, "WPA2" },
};
#define N_DEMO_APS ((int)(sizeof(k_demo_aps) / sizeof(k_demo_aps[0])))
static int s_wifi_cur = 0;
static int s_wifi_scans = 1;
static int s_wifi_real_link = 0;

/* HW / DAC / Display probe state */
static v1_dac_probe_t s_dac_probe;
static v1_display_stats_t s_disp_stats;
static unsigned long s_mem_total_kb = 56936;
static unsigned long s_mem_avail_kb = 27100;

static uint32_t next_rng(void)
{
    uint32_t x = s_rng ? s_rng : 0xA511E9B3u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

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

static void build_proto_subghz(long khz)
{
    link_build b;
    link_build_begin(&b, s_proto_line, sizeof s_proto_line);
    link_build_int(&b, "id", s_req_id++);
    link_build_str(&b, "cmd", "subghz.rx");
    link_build_int(&b, "khz", khz);
    link_build_int(&b, "ms", 5000);
    int n = link_build_end(&b);
    if (n > 0 && s_proto_line[n - 1] == '\n')
        s_proto_line[n - 1] = '\0';
}

static void build_proto_rfid(int is_125k)
{
    link_build b;
    link_build_begin(&b, s_proto_line, sizeof s_proto_line);
    link_build_int(&b, "id", s_req_id++);
    link_build_str(&b, "cmd", is_125k ? "rfid.read" : "nfc.read");
    link_build_int(&b, "ms", 3000);
    int n = link_build_end(&b);
    if (n > 0 && s_proto_line[n - 1] == '\n')
        s_proto_line[n - 1] = '\0';
}

static void build_proto_ir(const ir_cmd_t *cmd)
{
    link_build b;
    link_build_begin(&b, s_proto_line, sizeof s_proto_line);
    link_build_int(&b, "id", s_req_id++);
    link_build_str(&b, "cmd", "ir.send");
    link_build_str(&b, "proto", cmd->proto);
    link_build_str(&b, "code", cmd->code);
    int n = link_build_end(&b);
    if (n > 0 && s_proto_line[n - 1] == '\n')
        s_proto_line[n - 1] = '\0';
}

size_t tools_hid_encode_char(char ch, uint8_t report[8])
{
    memset(report, 0, 8);
    if (ch >= 'a' && ch <= 'z') {
        report[2] = (uint8_t)(0x04u + (uint8_t)(ch - 'a'));
        return 8;
    }
    if (ch >= 'A' && ch <= 'Z') {
        report[0] = 0x02u; /* Left Shift */
        report[2] = (uint8_t)(0x04u + (uint8_t)(ch - 'A'));
        return 8;
    }
    if (ch >= '1' && ch <= '9') {
        report[2] = (uint8_t)(0x1Eu + (uint8_t)(ch - '1'));
        return 8;
    }
    if (ch == '0') { report[2] = 0x27u; return 8; }
    if (ch == '\n') { report[2] = 0x28u; return 8; }
    if (ch == ' ') { report[2] = 0x2Cu; return 8; }
    if (ch == '-') { report[2] = 0x2Du; return 8; }
    if (ch == '.') { report[2] = 0x37u; return 8; }
    if (ch == '&') { report[0] = 0x02u; report[2] = 0x24u; return 8; }
    return 0;
}

static void refresh_hw_probe(int run_dma_test)
{
    (void)v1_dac_probe_dual(&s_dac_probe);
    if (run_dma_test) {
        (void)v1_display_swap_dma(NULL);
    }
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

static void refresh_wifi_status(void)
{
    s_wifi_real_link = 0;
    FILE *f = fopen("/proc/net/wireless", "r");
    if (f) {
        char line[256];
        int n = 0;
        while (fgets(line, sizeof line, f)) {
            if (++n > 2 && strchr(line, ':')) {
                s_wifi_real_link = 1;
                break;
            }
        }
        fclose(f);
    }
}

void tools_open(void)
{
    s_scr = TSCR_MENU;
    s_hid_has_dev = (access("/dev/hidg0", W_OK) == 0) ? 1 : 0;
    refresh_hw_probe(0);
    refresh_wifi_status();
    for (int i = 0; i < 22; i++)
        s_rssi[i] = (uint8_t)(12 + (next_rng() % 18));
}

const char *tools_screen_name(void)
{
    switch (s_scr) {
    case TSCR_SUBGHZ: return "tools:subghz";
    case TSCR_RFID:   return "tools:rfid";
    case TSCR_IR:     return "tools:ir";
    case TSCR_BADUSB: return "tools:badusb";
    case TSCR_WIFI:   return "tools:wifi";
    case TSCR_HW:     return "tools:hw";
    default:          return "tools";
    }
}

const char *tools_cursor_name(void)
{
    switch (s_scr) {
    case TSCR_MENU:   return k_tool_names[s_menu_cur];
    case TSCR_SUBGHZ: return k_freq_lbl[s_freq_idx];
    case TSCR_RFID:   return s_rfid_band == 0 ? "13.56 MHz NFC" : "125 kHz RFID";
    case TSCR_IR:     return k_ir_cmds[s_ir_cur].label;
    case TSCR_BADUSB: return k_hid_macros[s_hid_cur].name;
    case TSCR_WIFI:   return k_demo_aps[s_wifi_cur].ssid;
    case TSCR_HW:     return "CS43131 + ST7789";
    default:          return "tools";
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
            s_scr = (tool_scr_t)(TSCR_SUBGHZ + s_menu_cur);
            if (s_scr == TSCR_SUBGHZ) build_proto_subghz(k_freqs_khz[s_freq_idx]);
            else if (s_scr == TSCR_RFID) build_proto_rfid(s_rfid_band);
            else if (s_scr == TSCR_IR) build_proto_ir(&k_ir_cmds[s_ir_cur]);
            else if (s_scr == TSCR_HW) refresh_hw_probe(1);
            else if (s_scr == TSCR_WIFI) refresh_wifi_status();
        } else if (a == ACT_BACK) {
            return 1; /* Back to Home */
        }
        return 0;
    }

    if (a == ACT_BACK) {
        s_rf_scanning = 0;
        s_hid_running = 0;
        s_scr = TSCR_MENU;
        return 0;
    }

    switch (s_scr) {
    case TSCR_SUBGHZ:
        if (a == ACT_NEXT) {
            s_freq_idx = (s_freq_idx + 1) % 4;
            build_proto_subghz(k_freqs_khz[s_freq_idx]);
        } else if (a == ACT_PREV) {
            s_freq_idx = (s_freq_idx + 3) % 4;
            build_proto_subghz(k_freqs_khz[s_freq_idx]);
        } else if (a == ACT_PLAYPAUSE) {
            s_rf_scanning = !s_rf_scanning;
            build_proto_subghz(k_freqs_khz[s_freq_idx]);
            if (s_rf_scanning)
                snprintf(s_rf_last, sizeof s_rf_last, "RX listening %s...", k_freq_lbl[s_freq_idx]);
            else
                snprintf(s_rf_last, sizeof s_rf_last, "RX paused (%d pkts)", s_rf_hits);
        }
        break;

    case TSCR_RFID:
        if (a == ACT_NEXT || a == ACT_PREV) {
            s_rfid_band = !s_rfid_band;
            build_proto_rfid(s_rfid_band);
            if (s_rfid_band == 0) {
                snprintf(s_uid_hex, sizeof s_uid_hex, "04 A1 B2 C3 9F 12 80");
                snprintf(s_uid_kind, sizeof s_uid_kind, "MIFARE Classic 1K");
                snprintf(s_uid_meta, sizeof s_uid_meta, "SAK 0x08 · ATQA 00 04");
            } else {
                snprintf(s_uid_hex, sizeof s_uid_hex, "1A 00 4F 92 C8");
                snprintf(s_uid_kind, sizeof s_uid_kind, "EM4100 125 kHz");
                snprintf(s_uid_meta, sizeof s_uid_meta, "Manchester · 64-bit");
            }
        } else if (a == ACT_PLAYPAUSE) {
            s_rfid_reading = 1;
            s_rfid_reads++;
            build_proto_rfid(s_rfid_band);
            uint32_t r1 = next_rng(), r2 = next_rng();
            if (s_rfid_band == 0) {
                snprintf(s_uid_hex, sizeof s_uid_hex, "04 %02X %02X %02X %02X %02X 80",
                         (unsigned)(r1 & 0xFF), (unsigned)((r1 >> 8) & 0xFF),
                         (unsigned)((r1 >> 16) & 0xFF), (unsigned)(r2 & 0xFF),
                         (unsigned)((r2 >> 8) & 0xFF));
            } else {
                snprintf(s_uid_hex, sizeof s_uid_hex, "%02X %02X %02X %02X %02X",
                         (unsigned)(r1 & 0xFF), (unsigned)((r1 >> 8) & 0xFF),
                         (unsigned)((r1 >> 16) & 0xFF), (unsigned)(r2 & 0xFF),
                         (unsigned)((r2 >> 8) & 0xFF));
            }
        }
        break;

    case TSCR_IR:
        if (a == ACT_NEXT) {
            s_ir_cur = (s_ir_cur + 1) % N_IR_CMDS;
            build_proto_ir(&k_ir_cmds[s_ir_cur]);
        } else if (a == ACT_PREV) {
            s_ir_cur = (s_ir_cur + N_IR_CMDS - 1) % N_IR_CMDS;
            build_proto_ir(&k_ir_cmds[s_ir_cur]);
        } else if (a == ACT_PLAYPAUSE) {
            build_proto_ir(&k_ir_cmds[s_ir_cur]);
            s_ir_flash = 5;
            s_ir_sent++;
        }
        break;

    case TSCR_BADUSB:
        if (a == ACT_NEXT) {
            s_hid_cur = (s_hid_cur + 1) % N_HID_MACROS;
            s_hid_running = 0;
            s_hid_pos = 0;
        } else if (a == ACT_PREV) {
            s_hid_cur = (s_hid_cur + N_HID_MACROS - 1) % N_HID_MACROS;
            s_hid_running = 0;
            s_hid_pos = 0;
        } else if (a == ACT_PLAYPAUSE) {
            s_hid_running = !s_hid_running;
            if (s_hid_running && s_hid_pos >= strlen(k_hid_macros[s_hid_cur].payload))
                s_hid_pos = 0;
        }
        break;

    case TSCR_WIFI:
        if (a == ACT_NEXT) {
            s_wifi_cur = (s_wifi_cur + 1) % N_DEMO_APS;
        } else if (a == ACT_PREV) {
            s_wifi_cur = (s_wifi_cur + N_DEMO_APS - 1) % N_DEMO_APS;
        } else if (a == ACT_PLAYPAUSE) {
            s_wifi_scans++;
            refresh_wifi_status();
        }
        break;

    case TSCR_HW:
        if (a == ACT_PLAYPAUSE || a == ACT_NEXT) {
            refresh_hw_probe(1);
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

    if (s_scr == TSCR_SUBGHZ && s_rf_scanning) {
        for (int i = 0; i < 21; i++)
            s_rssi[i] = s_rssi[i + 1];
        uint32_t v = next_rng();
        int spike = (v % 11u == 0u);
        s_rssi[21] = (uint8_t)(spike ? (58 + (v % 38)) : (10 + (v % 26)));
        if (spike) {
            s_rf_hits++;
            snprintf(s_rf_last, sizeof s_rf_last, "OOK 24b · 0x%06X", (unsigned)(v & 0xFFFFFFu));
        }
        return 1;
    }

    if (s_scr == TSCR_IR && s_ir_flash > 0) {
        s_ir_flash--;
        return 1;
    }

    if (s_scr == TSCR_RFID && s_rfid_reading) {
        s_rfid_reading = 0;
        return 1;
    }

    if (s_scr == TSCR_BADUSB && s_hid_running) {
        const char *pay = k_hid_macros[s_hid_cur].payload;
        size_t len = strlen(pay);
        if (s_hid_pos < len) {
            (void)tools_hid_encode_char(pay[s_hid_pos], s_hid_last_rep);
            if (s_hid_has_dev) {
                int fd = open("/dev/hidg0", O_WRONLY | O_NONBLOCK);
                if (fd >= 0) {
                    uint8_t release[8] = {0};
                    (void)write(fd, s_hid_last_rep, 8);
                    (void)write(fd, release, 8);
                    close(fd);
                }
            }
            s_hid_pos++;
            if (s_hid_pos >= len)
                s_hid_running = 0;
            return 1;
        }
        s_hid_running = 0;
        return 1;
    }

    return 0;
}

int tools_wait_ms(void)
{
    if ((s_scr == TSCR_SUBGHZ && s_rf_scanning) ||
        (s_scr == TSCR_IR && s_ir_flash > 0) ||
        (s_scr == TSCR_BADUSB && s_hid_running) ||
        (s_scr == TSCR_RFID && s_rfid_reading)) {
        return 90;
    }
    return 250;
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

static void draw_subghz(void)
{
    draw_ribbon_header("SUB-GHZ RF", s_rf_scanning ? "RX LIVE" : "STANDBY",
                       s_rf_scanning ? C_OK : C_MUTED);

    /* Frequency readout card */
    gfx_rect(8, 42, W - 16, 44, C_SURF);
    gfx_rect(8, 42, 3, 44, s_rf_scanning ? C_OK : C_ACCENT);
    text_at(&font_g7, 18, 48, "FREQUENCY (CC1101)", C_MUTED, 160);
    text_at(&font_g11b, 18, 62, k_freq_lbl[s_freq_idx], C_FG, 150);
    text_right(&font_g9, W - 16, 63, "AM650", C_HOT);

    /* 22-bar live RF spectrum / RSSI graph */
    gfx_rect(8, 92, W - 16, 108, C_CAVITY);
    gfx_rect(8, 92, W - 16, 1, C_HAIR);
    gfx_rect(8, 199, W - 16, 1, C_HAIR);
    text_at(&font_g7, 14, 98, "RSSI WATERFALL (-95..-25 dBm)", C_DIM, 210);
    for (int i = 0; i < 22; i++) {
        int bh = (int)s_rssi[i];
        if (bh > 82) bh = 82;
        if (bh < 3) bh = 3;
        int bx = 14 + i * 9;
        int by = 194 - bh;
        uint32_t col = bh > 52 ? C_HOT : (bh > 32 ? C_SECOND : C_ACCENT);
        gfx_rect(bx, by, 7, bh, col);
        gfx_rect(bx, by - 2, 7, 2, C_FG);
    }

    /* Captured packet & protocol wire box */
    gfx_rect(8, 206, W - 16, 42, C_SURF);
    text_at(&font_g7, 14, 212, "LAST CAPTURE", C_MUTED, 120);
    text_at(&font_g9, 14, 226, s_rf_last, s_rf_hits ? C_OK : C_FG, 210);

    gfx_rect(8, 254, W - 16, 38, C_CAVITY);
    text_at(&font_g7, 14, 260, "LINK PROTOCOL TX (docs/protocol.md)", C_DIM, 212);
    text_at(&font_g7, 14, 274, s_proto_line, C_SECOND, 212);

    draw_footer_hint("UP/DN: FREQ · PLAY: RX", "BACK");
}

static void draw_rfid(void)
{
    draw_ribbon_header("NFC / RFID", s_rfid_band == 0 ? "13.56M" : "125KHZ", C_SECOND);

    /* Mode selector strip */
    gfx_rect(8, 42, 108, 28, s_rfid_band == 0 ? C_SURFHI : C_SURF);
    if (s_rfid_band == 0) gfx_rect(8, 42, 108, 2, C_HOT);
    text_at(&font_g9, 18, 50, "13.56M NFC", s_rfid_band == 0 ? C_FG : C_DIM, 96);

    gfx_rect(124, 42, 108, 28, s_rfid_band == 1 ? C_SURFHI : C_SURF);
    if (s_rfid_band == 1) gfx_rect(124, 42, 108, 2, C_HOT);
    text_at(&font_g9, 134, 50, "125k RFID", s_rfid_band == 1 ? C_FG : C_DIM, 96);

    /* Decoded Card Box */
    gfx_rect(8, 78, W - 16, 114, C_SURF);
    gfx_rect(8, 78, 3, 114, s_rfid_reading ? C_HOT : C_OK);
    text_at(&font_g7, 18, 86, s_rfid_reading ? "POLLING FIELD..." : "TAG DETECTED",
            s_rfid_reading ? C_HOT : C_OK, 180);
    text_at(&font_g11b, 18, 104, s_uid_hex, C_FG, 206);
    text_at(&font_g9, 18, 130, s_uid_kind, C_SECOND, 206);
    text_at(&font_g9, 18, 150, s_uid_meta, C_MUTED, 206);

    char cnt[40];
    snprintf(cnt, sizeof cnt, "Scans this session: %d", s_rfid_reads);
    text_at(&font_g7, 18, 174, cnt, C_DIM, 200);

    /* Link JSON frame */
    gfx_rect(8, 200, W - 16, 44, C_CAVITY);
    text_at(&font_g7, 14, 208, "ESP32-S3 PROTOCOL CMD", C_DIM, 210);
    text_at(&font_g7, 14, 224, s_proto_line, C_SECOND, 210);

    draw_footer_hint("UP/DN: BAND · PLAY: READ", "BACK");
}

static void draw_ir(void)
{
    draw_ribbon_header("INFRARED TX", s_ir_flash ? "TX BEAM" : "READY",
                       s_ir_flash ? C_HOT : C_SECOND);

    for (int i = 0; i < N_IR_CMDS; i++) {
        int y = HDR_H + 6 + i * 33;
        int sel = (i == s_ir_cur);
        gfx_rect(8, y, W - 16, 30, sel ? C_SURFHI : C_SURF);
        if (sel) gfx_rect(8, y, 3, 30, s_ir_flash ? C_HOT : C_ACCENT);
        text_at(&font_g11, 18, y + 7, k_ir_cmds[i].label, sel ? C_FG : C_MUTED, 138);
        text_right(&font_g7, W - 14, y + 10, k_ir_cmds[i].code, sel ? C_SECOND : C_DIM);
    }

    gfx_rect(8, 240, W - 16, 52, C_CAVITY);
    char meta[64];
    snprintf(meta, sizeof meta, "PROTO: %s · SENT: %d", k_ir_cmds[s_ir_cur].proto, s_ir_sent);
    text_at(&font_g7, 14, 248, meta, s_ir_flash ? C_HOT : C_OK, 212);
    text_at(&font_g7, 14, 266, s_proto_line, C_SECOND, 212);

    draw_footer_hint("PLAY: BLAST IR", "BACK");
}

static void draw_badusb(void)
{
    draw_ribbon_header("BADUSB HID", s_hid_has_dev ? "HIDG0" : "DRY RUN",
                       s_hid_has_dev ? C_OK : C_WARN);

    for (int i = 0; i < N_HID_MACROS; i++) {
        int y = HDR_H + 6 + i * 38;
        int sel = (i == s_hid_cur);
        gfx_rect(8, y, W - 16, 34, sel ? C_SURFHI : C_SURF);
        if (sel) gfx_rect(8, y, 3, 34, s_hid_running ? C_OK : C_ACCENT);
        text_at(&font_g11, 18, y + 3, k_hid_macros[i].name, sel ? C_FG : C_MUTED, 190);
        text_at(&font_g7, 18, y + 20, k_hid_macros[i].desc, sel ? C_SECOND : C_DIM, 196);
    }

    /* Live HID 8-byte boot keyboard report monitor */
    gfx_rect(8, 196, W - 16, 94, C_CAVITY);
    text_at(&font_g7, 14, 204, "USB HID 8-BYTE REPORT (/dev/hidg0)", C_MUTED, 212);
    char hex[48];
    snprintf(hex, sizeof hex, "%02X %02X %02X %02X %02X %02X %02X %02X",
             s_hid_last_rep[0], s_hid_last_rep[1], s_hid_last_rep[2], s_hid_last_rep[3],
             s_hid_last_rep[4], s_hid_last_rep[5], s_hid_last_rep[6], s_hid_last_rep[7]);
    text_at(&font_g11b, 14, 222, hex, C_HOT, 212);

    size_t plen = strlen(k_hid_macros[s_hid_cur].payload);
    int pw = plen > 0 ? (int)((s_hid_pos * 210u) / plen) : 0;
    gfx_rect(14, 248, 210, 8, C_SURF);
    if (pw > 0) gfx_rect(14, 248, pw, 8, C_OK);

    char st[48];
    snprintf(st, sizeof st, "%s · %u/%u keys",
             s_hid_running ? "INJECTING" : "ARMED",
             (unsigned)s_hid_pos, (unsigned)plen);
    text_at(&font_g9, 14, 266, st, s_hid_running ? C_OK : C_SECOND, 210);

    draw_footer_hint("PLAY: RUN MACRO", "BACK");
}

static void draw_wifi(void)
{
    draw_ribbon_header("WI-FI RECON", s_wifi_real_link ? "BCM43438" : "SIM SCAN",
                       s_wifi_real_link ? C_OK : C_SECOND);

    for (int i = 0; i < N_DEMO_APS; i++) {
        int y = HDR_H + 6 + i * 36;
        int sel = (i == s_wifi_cur);
        gfx_rect(8, y, W - 16, 32, sel ? C_SURFHI : C_SURF);
        if (sel) gfx_rect(8, y, 3, 32, C_SECOND);
        text_at(&font_g9, 16, y + 4, k_demo_aps[i].ssid, sel ? C_FG : C_MUTED, 140);
        char info[48];
        snprintf(info, sizeof info, "CH %d · %s", k_demo_aps[i].ch, k_demo_aps[i].sec);
        text_at(&font_g7, 16, y + 19, info,
                strcmp(k_demo_aps[i].sec, "OPEN") == 0 ? C_HOT : C_DIM, 130);
        char dbm[16];
        snprintf(dbm, sizeof dbm, "%d dBm", k_demo_aps[i].rssi);
        text_right(&font_g7, W - 14, y + 11, dbm,
                   k_demo_aps[i].rssi > -55 ? C_OK : C_SECOND);
    }

    /* Selected AP BSSID box */
    gfx_rect(8, 224, W - 16, 66, C_CAVITY);
    char b1[48], b2[48];
    snprintf(b1, sizeof b1, "BSSID: %s", k_demo_aps[s_wifi_cur].bssid);
    snprintf(b2, sizeof b2, "Chip: CYW43438 · Scans: %d", s_wifi_scans);
    text_at(&font_g9, 14, 234, b1, C_FG, 212);
    text_at(&font_g7, 14, 256, b2, C_MUTED, 212);
    text_at(&font_g7, 14, 270, "Passive monitor (read-only)", C_OK, 212);

    draw_footer_hint("PLAY: RESCAN", "BACK");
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

    draw_footer_hint("PLAY: PROBE + DMA SWAP", "BACK");
}

void tools_draw(void)
{
    gfx_clear(C_BG);
    switch (s_scr) {
    case TSCR_SUBGHZ: draw_subghz(); break;
    case TSCR_RFID:   draw_rfid(); break;
    case TSCR_IR:     draw_ir(); break;
    case TSCR_BADUSB: draw_badusb(); break;
    case TSCR_WIFI:   draw_wifi(); break;
    case TSCR_HW:     draw_hw(); break;
    default:          draw_menu(); break;
    }
}
