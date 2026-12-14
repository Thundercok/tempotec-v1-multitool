/*
 * Interactive host simulator harness for the real TempoTec V1 C player (player/src/).
 * Links directly against player/src C modules without modifying device source files.
 *
 * Usage: player_sim CARD_ROOT STATE_DIR FRAME_RAW_PATH
 *
 * Stdin commands (one per line):
 *   KEY <PLAYPAUSE|PLAY_HOLD|NEXT|PREV|BACK|POWER|VOL_UP|VOL_DOWN> [repeat]
 *   DUMP
 *   QUIT
 *
 * Stdout emits one JSON status line after each rendered frame or status update.
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#include "backlight.h"
#include "engine.h"
#include "gfx.h"
#include "input.h"
#include "settings.h"
#include "ui.h"
#include "wifi_ui.h"

/* Simulated backlight hooks (replaces host no-op src/backlight.c so the web preview
 * reflects real screen-off / key-lock / brightness changes from player/src/ui.c). */
static int sim_bl_on = 1;
static int sim_bl_level = 80;
static int sim_batt_pct = 84;
static int sim_charging = 0;

void backlight_init(void) { sim_bl_on = 1; }
void backlight_set(int on) { sim_bl_on = on ? 1 : 0; }
void backlight_level(int v) { sim_bl_level = v; }
void backlight_close(void) { sim_bl_on = 1; }

static volatile sig_atomic_t stop_flag = 0;

static void on_sig(int s)
{
    (void)s;
    stop_flag = 1;
}

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void json_print_escaped(const char *s)
{
    putchar('"');
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            if (*p == '"' || *p == '\\') {
                putchar('\\');
                putchar((int)*p);
            } else if (*p == '\n') {
                fputs("\\n", stdout);
            } else if (*p == '\r') {
                fputs("\\r", stdout);
            } else if (*p == '\t') {
                fputs("\\t", stdout);
            } else if (*p < 0x20) {
                printf("\\u%04x", (unsigned)*p);
            } else {
                putchar((int)*p);
            }
        }
    }
    putchar('"');
}

static unsigned long frame_seq = 0;

static void emit_frame_and_status(const char *frame_path, const char *tmp_path,
                                  int write_frame, const char *screen_override)
{
    if (write_frame) {
        if (gfx_dump_raw(tmp_path) == 0) {
            rename(tmp_path, frame_path);
            frame_seq++;
        }
    }

    v1_uac2_state_t dac;
    ui_dac_get_state(&dac);
    int ir_preset = 0;
    unsigned ir_rate = 48000u, ir_tx_count = 0u, ir_last_frames = 0u;
    ui_ir_status(&ir_preset, &ir_rate, &ir_tx_count, &ir_last_frames);

    int sig_wave = 0, sig_invert = 0, sig_level = 0;
    unsigned sig_freq = 1000u, sig_tx = 0u, sig_frames = 0u;
    ui_siggen_status(&sig_wave, &sig_freq, &sig_invert, &sig_level, &sig_tx, &sig_frames);

    int v_idx = 0, v_qr = 0, v_code = 0, v_rem = 30;
    char v_label[40] = "", v_qr_text[64] = "";
    ui_vault_status(&v_idx, &v_qr, &v_code, &v_rem, v_label, sizeof v_label, v_qr_text, sizeof v_qr_text);

    int net_active = 0, net_http = 0;
    unsigned net_drops = 0u;
    char net_diag[72] = "";
    ui_usbnet_status(&net_active, &net_http, &net_drops, net_diag, sizeof net_diag);

    int hx_idx = 0, hx_count = 0;
    unsigned hx_off = 0u, hx_size = 0u;
    char hx_name[64] = "", hx_sha[65] = "";
    ui_hex_status(&hx_idx, &hx_count, &hx_off, &hx_size, hx_name, sizeof hx_name, hx_sha, sizeof hx_sha);

    int cue_act = 0, cue_nt = 0, cue_cur = 0;
    char cue_alb[64] = "", cue_trk[64] = "";
    ui_cue_status(&cue_act, &cue_nt, &cue_cur, cue_alb, sizeof cue_alb, cue_trk, sizeof cue_trk);

    const char *scr = screen_override ? screen_override : ui_screen();
    printf("{\"frame\":%lu,\"screen\":", frame_seq);
    json_print_escaped(scr);
    printf(",\"device_name\":");
    json_print_escaped(ui_device_name());
    printf(",\"dir\":");
    json_print_escaped(ui_dir());
    printf(",\"cursor\":");
    json_print_escaped(screen_override ? "" : ui_cursor_name());
    printf(",\"now\":");
    json_print_escaped(ui_now_path());
    printf(",\"vault_label\":");
    json_print_escaped(v_label);
    printf(",\"vault_qr_text\":");
    json_print_escaped(v_qr_text);
    printf(",\"usbnet_diag\":");
    json_print_escaped(net_diag);
    printf(",\"hex_name\":");
    json_print_escaped(hx_name);
    printf(",\"hex_sha256\":");
    json_print_escaped(hx_sha);
    printf(",\"autoeq_name\":");
    json_print_escaped(ui_autoeq_active_name());
    printf(",\"cue_album\":");
    json_print_escaped(cue_alb);
    printf(",\"cue_track\":");
    json_print_escaped(cue_trk);
    printf(",\"vol\":%d,\"state\":%d,\"elapsed\":%llu,\"length\":%llu,\"rate\":%u,\"menu\":%d,\"favs\":%d,\"queue\":%d,\"bl_on\":%d,\"bl_level\":%d,\"batt_pct\":%d,\"charging\":%d,\"dac_mode\":%d,\"dac_rate\":%u,\"dac_filter\":%d,\"dac_gain\":%d,\"dac_vol_steps\":%u,\"dac_vol_db10\":%d,\"dac_fb_q16\":%u,\"dac_packets\":%u,\"dac_clk_reg\":%u,\"dac_sig_reg\":%u,\"usb_state\":%d,\"usb_ro\":%d,\"accent\":%d,\"ir_cat\":%d,\"ir_preset\":%d,\"ir_rate\":%u,\"ir_tx_count\":%u,\"ir_last_frames\":%u,\"ir_custom_count\":%d,\"ir_total_count\":%d,\"sig_wave\":%d,\"sig_freq\":%u,\"sig_invert\":%d,\"sig_level\":%d,\"sig_tx_count\":%u,\"vault_idx\":%d,\"vault_qr\":%d,\"vault_code\":%d,\"vault_rem\":%d,\"usbnet_active\":%d,\"usbnet_http\":%d,\"usbnet_drops\":%u,\"hex_idx\":%d,\"hex_count\":%d,\"hex_offset\":%u,\"hex_size\":%u,\"rg_mode\":%d,\"autoeq_count\":%d,\"autoeq_on\":%d,\"cue_active\":%d,\"cue_tracks\":%d,\"cue_cursor\":%d}\n",
           engine_volume(),
           (int)engine_state(),
           engine_elapsed_ms(),
           engine_length_ms(),
           engine_rate(),
           ui_menu_open(),
           ui_favorites(),
           ui_queue_len(),
           sim_bl_on,
           sim_bl_level,
           sim_batt_pct,
           sim_charging,
           (int)dac.mode,
           (unsigned)dac.sample_rate_hz,
           (int)dac.filter,
           dac.gain_high,
           (unsigned)dac.hw_vol_steps,
           v1_uac2_volume_db_x10(dac.hw_vol_steps),
           (unsigned)dac.async_feedback_q16,
           (unsigned)dac.packet_count,
           (unsigned)dac.last_clk_reg,
           (unsigned)dac.last_sig_reg,
           ui_usb_state(),
           ui_usb_get_ro(),
           ui_accent(),
           ui_ir_cat(),
           ir_preset,
           ir_rate,
           ir_tx_count,
           ir_last_frames,
           ui_ir_custom_count(),
           ui_ir_total_count(),
           sig_wave,
           sig_freq,
           sig_invert,
           sig_level,
           sig_tx,
           v_idx,
           v_qr,
           v_code,
           v_rem,
           net_active,
           net_http,
           net_drops,
           hx_idx,
           hx_count,
           hx_off,
           hx_size,
           ui_replaygain_get(),
           ui_autoeq_count(),
           ui_autoeq_eq_on(),
           cue_act,
           cue_nt,
           cue_cur);
    fflush(stdout);
}

static action_t parse_action(const char *name)
{
    if (strcmp(name, "PLAYPAUSE") == 0) return ACT_PLAYPAUSE;
    if (strcmp(name, "PLAY_HOLD") == 0) return ACT_PLAY_HOLD;
    if (strcmp(name, "NEXT") == 0)      return ACT_NEXT;
    if (strcmp(name, "PREV") == 0)      return ACT_PREV;
    if (strcmp(name, "BACK") == 0)      return ACT_BACK;
    if (strcmp(name, "POWER") == 0)     return ACT_POWER;
    if (strcmp(name, "VOL_UP") == 0)    return ACT_VOL_UP;
    if (strcmp(name, "VOL_DOWN") == 0)  return ACT_VOL_DOWN;
    return ACT_NONE;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: %s CARD_ROOT STATE_DIR FRAME_RAW_PATH\n", argv[0]);
        return 2;
    }
    const char *card_root = argv[1];
    const char *state_dir = argv[2];
    const char *frame_path = argv[3];

    char tmp_path[1024];
    snprintf(tmp_path, sizeof tmp_path, "%s.tmp", frame_path);

    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    signal(SIGPIPE, SIG_IGN);

    settings_set_dir(state_dir);
    int volume = 12;
    if (settings_load_volume(&volume) != 0)
        volume = 12;

    if (gfx_open_memory(240, 320) != 0) {
        fprintf(stderr, "player_sim: gfx_open_memory failed\n");
        return 1;
    }
    if (engine_start(volume) != 0) {
        fprintf(stderr, "player_sim: engine_start failed\n");
        gfx_close();
        return 1;
    }

    backlight_init();
    /* Render real boot splash first while reading card/index, matching main.c */
    ui_splash("Reading the card\u2026");
    emit_frame_and_status(frame_path, tmp_path, 1, "splash");

    ui_init(card_root);
    ui_index_wait();
    /* Host simulator has no wlan0 radio; seed realistic demo APs so
     * Settings > Wi-Fi and the password picker work interactively. */
    wifi_test_add_ap("Studio-5G", "WPA3", -42);
    wifi_test_add_ap("HomeLab-24", "WPA2", -54);
    wifi_test_add_ap("CafeGuest", "OPEN", -68);
    wifi_test_add_ap("LegacyRouter", "WEP", -79);
    ui_set_battery(sim_batt_pct, sim_charging);
    ui_mark(now_ms());

    int splash_active = 1;
    int splash_hold = 0;
    long splash_until = now_ms() + 1200L;

    char inbuf[1024];
    size_t inlen = 0;
    int last_bl = sim_bl_on;
    long last_emit = now_ms();

    while (!stop_flag) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);

        int wait = ui_wait_ms(now_ms());
        if (wait < 20) wait = 20;
        if (wait > 80) wait = 80;
        struct timeval tv = { 0, wait * 1000 };

        int sel = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
        int force_emit = 0;

        if (sel > 0 && FD_ISSET(STDIN_FILENO, &rfds)) {
            ssize_t n = read(STDIN_FILENO, inbuf + inlen, sizeof(inbuf) - 1 - inlen);
            if (n <= 0) {
                if (n == 0 || errno != EINTR)
                    break;
            } else {
                inlen += (size_t)n;
                inbuf[inlen] = '\0';

                char *line = inbuf;
                char *nl;
                while ((nl = strchr(line, '\n')) != NULL) {
                    *nl = '\0';
                    if (strncmp(line, "QUIT", 4) == 0) {
                        stop_flag = 1;
                        break;
                    } else if (strncmp(line, "DUMP", 4) == 0) {
                        force_emit = 1;
                    } else if (strncmp(line, "SPLASH", 6) == 0) {
                        if (splash_active) {
                            splash_active = 0;
                            splash_hold = 0;
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        } else {
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            splash_active = 1;
                            splash_hold = 1;
                            splash_until = 0;
                            ui_splash("Reading the card\u2026");
                            emit_frame_and_status(frame_path, tmp_path, 1, "splash");
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "CHARGE", 6) == 0) {
                        int val = -1, pct = -1;
                        int matched = sscanf(line + 6, "%d %d", &val, &pct);
                        if (matched >= 1 && (val == 0 || val == 1))
                            sim_charging = val;
                        else
                            sim_charging = sim_charging ? 0 : 1;
                        if (matched >= 2 && pct >= 0 && pct <= 100)
                            sim_batt_pct = pct;
                        ui_set_battery(sim_batt_pct, sim_charging);
                        ui_mark(now_ms());
                        if (!splash_active) {
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                        } else {
                            emit_frame_and_status(frame_path, tmp_path, 0, "splash");
                        }
                        last_emit = now_ms();
                    } else if (strncmp(line, "DAC ", 4) == 0) {
                        char sub[24] = {0};
                        unsigned long arg = 0;
                        int matched = sscanf(line + 4, "%23s %lu", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) {
                                splash_active = 0;
                                splash_hold = 0;
                            }
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            if (strcmp(sub, "OPEN") == 0) {
                                ui_dac_open();
                            } else if (strcmp(sub, "STREAM") == 0 && matched >= 2) {
                                (void)ui_dac_set_streaming(arg ? 1 : 0);
                            } else if (strcmp(sub, "TOGGLE") == 0) {
                                v1_uac2_state_t cur;
                                ui_dac_get_state(&cur);
                                int on = (cur.mode == V1_UAC2_STREAMING || cur.mode == V1_UAC2_MUTED) ? 0 : 1;
                                (void)ui_dac_set_streaming(on);
                            } else if (strcmp(sub, "RATE") == 0 && matched >= 2) {
                                (void)ui_dac_set_rate((uint32_t)arg);
                            } else if (strcmp(sub, "VOL") == 0 && matched >= 2) {
                                (void)ui_dac_set_hw_vol((int)arg);
                            } else if (strcmp(sub, "FILTER") == 0 && matched >= 2) {
                                (void)ui_dac_set_filter((int)arg);
                            } else if (strcmp(sub, "GAIN") == 0 && matched >= 2) {
                                (void)ui_dac_set_gain(arg ? 1 : 0);
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "USB ", 4) == 0) {
                        char sub[24] = {0};
                        int arg = 0;
                        int matched = sscanf(line + 4, "%23s %d", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) {
                                splash_active = 0;
                                splash_hold = 0;
                            }
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            if (strcmp(sub, "RO") == 0 && matched >= 2) {
                                (void)ui_usb_set_ro(arg ? 1 : 0);
                            } else if (strcmp(sub, "CONNECT") == 0) {
                                ui_usb_open();
                            } else if (strcmp(sub, "EJECT") == 0) {
                                ui_usb_eject();
                            } else if (strcmp(sub, "TOGGLE") == 0) {
                                if (ui_usb_state() == 0)
                                    ui_usb_open();
                                else
                                    ui_usb_eject();
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "TOOL ", 5) == 0) {
                        char sub[24] = {0};
                        if (sscanf(line + 5, "%23s", sub) == 1) {
                            if (splash_active) {
                                splash_active = 0;
                                splash_hold = 0;
                            }
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            if (strcmp(sub, "BADUSB") == 0) {
                                ui_badusb_open();
                            } else if (strcmp(sub, "MODEM") == 0) {
                                ui_modem_open();
                            } else if (strcmp(sub, "IR") == 0) {
                                ui_ir_open();
                            } else if (strcmp(sub, "SIGGEN") == 0) {
                                ui_siggen_open();
                            } else if (strcmp(sub, "VAULT") == 0) {
                                ui_vault_open();
                            } else if (strcmp(sub, "USBNET") == 0) {
                                ui_usbnet_open();
                            } else if (strcmp(sub, "HEX") == 0) {
                                ui_hex_open();
                            } else if (strcmp(sub, "AUTOEQ") == 0) {
                                ui_autoeq_open();
                            } else if (strcmp(sub, "CUE") == 0) {
                                (void)ui_cue_open_first();
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "IR ", 3) == 0) {
                        char sub[24] = {0};
                        long arg = -1;
                        int matched = sscanf(line + 3, "%23s %ld", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) {
                                splash_active = 0;
                                splash_hold = 0;
                            }
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            if (strcmp(sub, "OPEN") == 0) {
                                ui_ir_open();
                            } else if (strcmp(sub, "RELOAD") == 0) {
                                (void)ui_ir_reload_custom();
                            } else if (strcmp(sub, "CAT") == 0 && matched >= 2) {
                                (void)ui_ir_set_cat((int)arg);
                            } else if (strcmp(sub, "SELECT") == 0 && matched >= 2) {
                                (void)ui_ir_select((int)arg);
                            } else if (strcmp(sub, "RATE") == 0 && matched >= 2) {
                                (void)ui_ir_set_rate((unsigned)arg);
                            } else if (strcmp(sub, "BLAST") == 0) {
                                if (engine_state() != ENG_STOPPED)
                                    engine_halt();
                                ui_ir_open();
                                (void)ui_ir_blast();
                            } else if (strcmp(sub, "SWEEP") == 0) {
                                if (engine_state() != ENG_STOPPED)
                                    engine_halt();
                                ui_ir_open();
                                (void)ui_ir_sweep(matched >= 2 ? (int)arg : -1);
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "SIGGEN ", 7) == 0) {
                        char sub[24] = {0};
                        long arg = 0;
                        int matched = sscanf(line + 7, "%23s %ld", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) { splash_active = 0; splash_hold = 0; }
                            ui_mark(now_ms());
                            if (!sim_bl_on) { ui_action(ACT_POWER); backlight_set(1); }
                            if (strcmp(sub, "OPEN") == 0) {
                                ui_siggen_open();
                            } else if (strcmp(sub, "WAVE") == 0 && matched >= 2) {
                                (void)ui_siggen_config((int)arg, 0, -1, -1);
                            } else if (strcmp(sub, "FREQ") == 0 && matched >= 2) {
                                (void)ui_siggen_config(-1, (unsigned)arg, -1, -1);
                            } else if (strcmp(sub, "INVERT") == 0 && matched >= 2) {
                                (void)ui_siggen_config(-1, 0, (int)arg, -1);
                            } else if (strcmp(sub, "LEVEL") == 0 && matched >= 2) {
                                (void)ui_siggen_config(-1, 0, -1, (int)arg);
                            } else if (strcmp(sub, "BURST") == 0) {
                                if (engine_state() != ENG_STOPPED)
                                    engine_halt();
                                ui_siggen_open();
                                (void)ui_siggen_burst();
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "VAULT ", 6) == 0) {
                        char sub[24] = {0};
                        int arg = 0;
                        int matched = sscanf(line + 6, "%23s %d", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) { splash_active = 0; splash_hold = 0; }
                            ui_mark(now_ms());
                            if (!sim_bl_on) { ui_action(ACT_POWER); backlight_set(1); }
                            if (strcmp(sub, "OPEN") == 0) {
                                ui_vault_open();
                            } else if (strcmp(sub, "SELECT") == 0 && matched >= 2) {
                                ui_vault_open();
                                (void)ui_vault_select(arg);
                            } else if (strcmp(sub, "QR") == 0 && matched >= 2) {
                                ui_vault_open();
                                (void)ui_vault_set_qr(arg);
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "USBNET ", 7) == 0) {
                        char sub[24] = {0};
                        int a1 = -1, a2 = -1;
                        char fname[64] = {0};
                        int matched = sscanf(line + 7, "%23s %d %d", sub, &a1, &a2);
                        if (matched >= 1) {
                            if (splash_active) { splash_active = 0; splash_hold = 0; }
                            ui_mark(now_ms());
                            if (!sim_bl_on) { ui_action(ACT_POWER); backlight_set(1); }
                            if (strcmp(sub, "OPEN") == 0) {
                                ui_usbnet_open();
                            } else if (strcmp(sub, "SET") == 0) {
                                ui_usbnet_open();
                                (void)ui_usbnet_set(a1, a2);
                            } else if (strcmp(sub, "DIAG") == 0) {
                                ui_usbnet_open();
                                (void)ui_usbnet_diag();
                            } else if (strcmp(sub, "DROP") == 0) {
                                if (sscanf(line + 7, "%*23s %63s", fname) == 1)
                                    ui_usbnet_note_drop(fname);
                                else
                                    ui_usbnet_note_drop("file");
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "HEX ", 4) == 0) {
                        char sub[24] = {0};
                        unsigned long arg = 0;
                        int matched = sscanf(line + 4, "%23s %lu", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) { splash_active = 0; splash_hold = 0; }
                            ui_mark(now_ms());
                            if (!sim_bl_on) { ui_action(ACT_POWER); backlight_set(1); }
                            if (strcmp(sub, "OPEN") == 0) {
                                ui_hex_open();
                            } else if (strcmp(sub, "SELECT") == 0 && matched >= 2) {
                                ui_hex_open();
                                (void)ui_hex_select((int)arg);
                            } else if (strcmp(sub, "OFFSET") == 0 && matched >= 2) {
                                (void)ui_hex_set_offset((unsigned)arg);
                            } else if (strcmp(sub, "HASH") == 0) {
                                ui_hex_open();
                                (void)ui_hex_hash();
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "AUDIO ", 6) == 0) {
                        char sub[24] = {0};
                        int arg = 0;
                        int matched = sscanf(line + 6, "%23s %d", sub, &arg);
                        if (matched >= 1) {
                            if (splash_active) { splash_active = 0; splash_hold = 0; }
                            ui_mark(now_ms());
                            if (!sim_bl_on) { ui_action(ACT_POWER); backlight_set(1); }
                            if (strcmp(sub, "RG") == 0 && matched >= 2) {
                                (void)ui_replaygain_set(arg);
                            } else if (strcmp(sub, "AUTOEQ_OPEN") == 0) {
                                ui_autoeq_open();
                            } else if (strcmp(sub, "AUTOEQ_APPLY") == 0 && matched >= 2) {
                                (void)ui_autoeq_apply(arg);
                            } else if (strcmp(sub, "CUE_OPEN") == 0) {
                                (void)ui_cue_open_first();
                            } else if (strcmp(sub, "CUE_PLAY") == 0 && matched >= 2) {
                                (void)ui_cue_open_first();
                                (void)ui_cue_play_track(arg);
                            }
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "ACCENT ", 7) == 0) {
                        int val = 0;
                        if (sscanf(line + 7, "%d", &val) == 1) {
                            ui_set_accent(val);
                            ui_mark(now_ms());
                            if (!sim_bl_on) {
                                ui_action(ACT_POWER);
                                backlight_set(1);
                            }
                            if (splash_active) {
                                ui_splash("Reading the card\u2026");
                                emit_frame_and_status(frame_path, tmp_path, 1, "splash");
                            } else {
                                ui_draw();
                                emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                            }
                            last_emit = now_ms();
                        }
                    } else if (strncmp(line, "NAME ", 5) == 0) {
                        const char *nm = line + 5;
                        while (*nm == ' ' || *nm == '\t') nm++;
                        ui_set_device_name(nm);
                        ui_mark(now_ms());
                        if (!sim_bl_on) {
                            ui_action(ACT_POWER);
                            backlight_set(1);
                        }
                        if (splash_active) {
                            ui_splash("Reading the card\u2026");
                            emit_frame_and_status(frame_path, tmp_path, 1, "splash");
                        } else {
                            ui_draw();
                            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                        }
                        last_emit = now_ms();
                    } else if (strncmp(line, "KEY ", 4) == 0) {
                        char act_name[32] = {0};
                        int rep = 0;
                        if (sscanf(line + 4, "%31s %d", act_name, &rep) >= 1) {
                            action_t act = parse_action(act_name);
                            if (act != ACT_NONE) {
                                if (splash_active) {
                                    splash_active = 0;
                                    splash_hold = 0;
                                    ui_mark(now_ms());
                                    if (!sim_bl_on) {
                                        ui_action(ACT_POWER);
                                        backlight_set(1);
                                    }
                                    ui_draw();
                                    force_emit = 1;
                                } else {
                                    ui_mark(now_ms());
                                    ui_set_repeat(rep > 0 ? rep : 0);
                                    ui_action(act);
                                    force_emit = 1;
                                }
                            }
                        }
                    }
                    line = nl + 1;
                }
                size_t rem = strlen(line);
                if (rem > 0 && line != inbuf)
                    memmove(inbuf, line, rem);
                inlen = rem;
                if (inlen >= sizeof(inbuf) - 1)
                    inlen = 0;
            }
        }

        if (stop_flag)
            break;

        long t = now_ms();
        if (splash_active) {
            if (!splash_hold && t >= splash_until) {
                splash_active = 0;
                ui_mark(t);
                ui_draw();
                emit_frame_and_status(frame_path, tmp_path, 1, NULL);
                last_emit = t;
            }
            continue;
        }

        ui_tick(t);
        if (engine_advanced()) {
            ui_track_advanced();
            force_emit = 1;
        }
        if (engine_finished()) {
            ui_track_finished();
            force_emit = 1;
        }

        int bl_changed = (sim_bl_on != last_bl);
        last_bl = sim_bl_on;

        if (ui_wants_draw()) {
            ui_draw();
            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
            last_emit = t;
        } else if (force_emit || bl_changed) {
            emit_frame_and_status(frame_path, tmp_path, 1, NULL);
            last_emit = t;
        } else {
            v1_uac2_state_t dac_now;
            ui_dac_get_state(&dac_now);
            int uac_live = (dac_now.mode == V1_UAC2_STREAMING || dac_now.mode == V1_UAC2_MUTED);
            int usb_busy = (ui_usb_state() != 0);
            if ((engine_state() == ENG_PLAYING || uac_live || usb_busy) && (t - last_emit) >= 200) {
                emit_frame_and_status(frame_path, tmp_path, usb_busy ? 1 : 0, NULL);
                last_emit = t;
            }
        }
    }

    ui_shutdown();
    engine_halt();
    engine_shutdown();
    backlight_close();
    gfx_close();
    return 0;
}
