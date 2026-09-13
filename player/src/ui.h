/* Screens: Home, the folder browser, Artists, Albums, Now Playing,
 * Favourites, the queue, settings. */
#ifndef PLAYER_UI_H
#define PLAYER_UI_H

#include "input.h"
#include "remote.h"
#include "v1_dac.h"

void ui_splash(const char *status);  /* an empty Home; draws, does not present */
void ui_boot_picture(void);          /* draws Home as the next start finds it; ends everything else */
int ui_boot_save(const char *path);  /* that, into a file for firmware/os/v1-boot.c */
void ui_init(const char *root);      /* reads settings and the last folder; opens Home */
void ui_action(action_t a);
/* How many times the key of the next ui_action has repeated (0: a press).
 * Held Next/Prev in the browser speed up, and wrap only on a press. */
void ui_set_repeat(int n);
void ui_set_lock(int on);            /* key lock with the screen off (tests) */
void ui_set_battery(int pct, int charging); /* simulated battery & charging state (host sim/tests) */
const char *ui_device_name(void);    /* active device name (default: "THUNDERCOCK") */
int ui_set_device_name(const char *name); /* updates & persists device name */
int ui_accent(void);                 /* 0=Paper, 1=Ice Blue, 2=Amber Pager, 3=Monochrome */
int ui_set_accent(int accent);       /* updates & persists the style */
void ui_dac_open(void);              /* opens the USB DAC screen directly */
int ui_dac_set_streaming(int on);    /* toggles UAC2 async streaming */
int ui_dac_set_rate(uint32_t hz);    /* switches PCM rate (44.1kHz..384kHz) */
int ui_dac_set_hw_vol(int steps);    /* sets dual CS43131 HW passthrough attenuation (0..192) */
int ui_dac_set_filter(int filter);   /* sets CS43131 filter (0 Fast, 1 Slow, 2 NOS) */
int ui_dac_set_gain(int high_gain);  /* sets CS43131 HP gain (0 Low 1.0V, 1 High 2.0V) */
void ui_dac_get_state(v1_uac2_state_t *out); /* copies current UAC2 state */
void ui_dac_get_probe(v1_dac_probe_t *out);  /* copies dual CS43131 I2C probe state */
void ui_usb_open(void);              /* starts USB mass storage (v1-usbdisk on) */
void ui_usb_eject(void);             /* cleanly detaches USB mass storage */
int ui_usb_state(void);              /* 0=OFF, 1=STARTING, 2=ON, 3=ENDING */
int ui_usb_get_ro(void);             /* 0=Read/Write (ro=0), 1=Read-Only (ro=1) */
int ui_usb_set_ro(int ro);           /* updates configfs lun.0/ro mode (persisted) */
/* Plug screen: opens over the current screen when the battery goes from
 * discharging to Charging/Full (a cable went in), closes when it goes back.
 * ui_sim_plug feeds one charging reading (host tests); the first reading
 * only sets the baseline. */
void ui_sim_plug(int charging);
int ui_plug_shown(void);             /* 1 while the plug screen shows */
const char *ui_plug_row(void);       /* plug screen: label of the row under the cursor */
/* Automatic USB Inspector overlay: auto-opens on USB peripheral connect,
 * closes cleanly on disconnect without blocking the UI thread. */
void ui_usb_inspect_set_root(const char *root); /* overrides sysfs root (tests) */
int  ui_usb_inspect_poll(void);      /* polls once; returns 1 if state changed */
int  ui_usb_inspect_shown(void);     /* 1 while the USB Inspector overlay shows */
int  ui_usb_inspect_tab(void);       /* active tab: 0=ID, 1=CAPS, 2=IFACE, 3=NOTES */
int  ui_usb_inspect_has_device(void);/* 1 if a valid device profile is active */
void ui_usb_inspect_close(void);     /* dismisses overlay (tests) */
#include <stddef.h>

/* Audio FSK Modem TX (Tools > Modem, loads /card/modem.txt or built-in default) */
void ui_modem_open(void);            /* opens the audio modem screen (tests) */
int ui_modem_reload(void);           /* rescans <root>/modem.txt; returns count */
int ui_modem_count(void);            /* number of available modem messages */
int ui_modem_from_card(void);        /* 1 if loaded from /card/modem.txt, 0 built-in */
int ui_modem_select(int idx);        /* selects active modem message index */
int ui_modem_tx(void);               /* transmits active message as 48 kHz FSK */
void ui_modem_status(int *idx, int *count, int *from_card,
                     unsigned *tx_count, unsigned *last_frames,
                     char *label, size_t lcap, char *text, size_t tcap);

void ui_ir_open(void);               /* opens the stereo Audio-to-IR Blaster screen */
int ui_ir_set_cat(int cat);          /* filters IR preset library (0=All, 1=TV, 2=Proj) */
int ui_ir_cat(void);                 /* returns active IR library category (0..2) */
int ui_ir_select(int idx);           /* selects IR preset index (built-in or custom .ir) */
int ui_ir_set_rate(unsigned rate_hz);/* sets IR audio carrier PCM rate (48000 or 96000 Hz) */
int ui_ir_blast(void);               /* transmits modulated stereo IR burst out 3.5mm jack */
int ui_ir_sweep(int cat);            /* TV-B-Gone power-off sweep (-1=active cat, 0=All, 1=TV, 2=Proj) */
int ui_ir_reload_custom(void);       /* rescans <root>/ir/ Flipper .ir files */
int ui_ir_custom_count(void);        /* count of custom Flipper .ir presets loaded */
int ui_ir_total_count(void);         /* built-in + custom IR preset count */
int ui_ir_get_custom_info(int cidx, char *name, size_t ncap, char *proto, size_t pcap,
                          unsigned *addr, unsigned *cmd, int *cat);
void ui_ir_status(int *preset_idx, unsigned *rate_hz,
                  unsigned *tx_count, unsigned *last_frames);

/* Audio Lab Signal & Sweep Generator (Tools > SigGen) */
void ui_siggen_open(void);
int ui_siggen_config(int wave, unsigned freq_hz, int invert_r, int level_idx);
int ui_siggen_start(void);
void ui_siggen_stop(void);
int ui_siggen_running(void);
int ui_siggen_burst(void);
void ui_siggen_status(int *wave, unsigned *freq_hz, int *invert_r,
                      int *level_idx, unsigned *tx_count, unsigned *last_frames);

/* Offline RFC 6238 TOTP 2FA Vault & Scannable QR Screen (Tools > Vault) */
void ui_vault_open(void);
int ui_vault_reload(void);
int ui_vault_count(void);
int ui_vault_from_card(void);
int ui_vault_clock_synced(void);
void ui_vault_set_clock_override(int enabled, int64_t unix_sec);
int ui_vault_select(int idx);
int ui_vault_set_qr(int on);
int ui_vault_entry_label(int idx, char *out, size_t cap);
void ui_vault_status(int *idx, int *qr_mode, int *code, int *rem_sec,
                     char *label, size_t lcap, char *qr_text, size_t qcap);

#include "bookmark.h"
#include "netdiag.h"
#include "serial_ui.h"
#include "smartpl.h"
#include "toolbox.h"

/* Wi-Fi Channel Congestion Radar & MicroSD BSSID CSV Logger */
int ui_wifi_radar_export_csv(void);
void ui_wifi_radar_select_ch(int ch);

/* USB-Serial (CDC-ACM) Pocket Console (Tools > USB Serial) */
void ui_serial_open(void);
void ui_serial_seed_sim(void);
int ui_serial_set_baud(int baud);
int ui_serial_send_beacon(void);
int ui_serial_set_frozen(int frozen);
void ui_serial_clear(void);
void ui_serial_get_state(v1_serial_console_t *out);

/* A-B Loop, Beat-Jump, LRC Synced Lyrics Scrubber, Sleep Fade, Smart Playlists */
int ui_ab_set_a(void);
int ui_ab_set_b(void);
int ui_ab_clear(void);
void ui_ab_state(long long *a_ms, long long *b_ms);
int ui_beat_jump(int delta_ms);

int ui_now_view_get(void);
int ui_now_view_set(int view);
int ui_lyrics_count(void);
int ui_lyrics_synced(void);
int ui_lyrics_active_line(void);
int ui_lyrics_get_line(int idx, long long *ms_out, char *text_out, size_t cap);
int ui_lyrics_jump(int idx);

int ui_sleep_set(int mode);          /* 0=Off, 15, 30, 60, -1=End of Track */
void ui_sleep_status(int *mode_out, int *rem_sec_out, int *fading_out);

typedef struct {
    char path[256];
    char title[128];
    char artist[128];
    int plays;
    long mtime;
} ui_smart_entry_t;

void ui_smart_open(int kind);
int ui_smart_play(int kind);
void ui_smart_counts(int out[3]);
int ui_smart_kind(void);
int ui_smart_track_count(void);
int ui_smart_get_track(int idx, ui_smart_entry_t *out);

/* MicroSD Hex Viewer & FIPS 180-4 SHA-256 Verifier (Tools > Hex / SHA) */
void ui_hex_open(void);
int ui_hex_select(int idx);
int ui_hex_set_offset(unsigned offset);
int ui_hex_hash(void);
void ui_hex_status(int *idx, int *count, unsigned *offset, unsigned *file_size,
                   char *name, size_t ncap, char *sha256, size_t scap);

/* Pocket Net Diagnostics (Tools > Net Diag) */
void ui_netdiag_open(void);
void ui_netdiag_refresh(void);
int ui_netdiag_set_view(int view);   /* 0=Ifaces/Routes, 1=ARP, 2=Ping/TCP */
int ui_netdiag_probe(const char *host, uint16_t port, int is_ping);
int ui_netdiag_export(void);
void ui_netdiag_get_snapshot(v1_netdiag_snapshot_t *out);
int ui_netdiag_view(void);
int ui_netdiag_exported(void);

/* Read-Only Rescue ISO / .img ConfigFS USB Mount (Tools > Rescue ISO) */
void ui_iso_open(void);
int ui_iso_reload(void);
int ui_iso_select(int idx);
int ui_iso_mount(int idx);
int ui_iso_eject(void);
int ui_iso_count(void);
int ui_iso_get_entry(int idx, v1_iso_entry_t *out);
void ui_iso_status(int *idx, int *count, int *mounted, int *cdrom,
                   char *active_name, size_t acap, char *selected_name, size_t scap);

/* ReplayGain, Parametric AutoEQ, Pitch-Locked Practice Speed & Folder Bookmarks */
int ui_replaygain_get(void);
int ui_replaygain_set(int rg_mode);  /* 0=Off, 1=Track, 2=Album */
int ui_speed_get(void);              /* 75, 100, or 125 */
int ui_speed_set(int pct);           /* pitch-preserving WSOLA speed preset */
int ui_bookmark_count(void);
int ui_bookmark_get(int idx, v1_bookmark_t *out);
int ui_bookmark_save_current(void);  /* saves current track & elapsed pos for its folder */
int ui_bookmark_jump(int idx);       /* resumes bookmarked track at saved position */
int ui_bookmark_clear(int idx);      /* removes folder bookmark at idx */
int ui_autoeq_count(void);
int ui_autoeq_apply(int idx);        /* -1 disables EQ, 0..N-1 loads profile */
const char *ui_autoeq_active_name(void);
int ui_autoeq_eq_on(void);
int ui_autoeq_profile_name(int idx, char *out, size_t cap);
int ui_cue_open_first(void);
int ui_cue_open_path(const char *cue_path);
int ui_cue_play_track(int track_idx);
void ui_cue_status(int *active, int *ntracks, int *cursor_idx,
                   char *album, size_t acap, char *track_title, size_t tcap);

const char *ui_dir(void);            /* folder on screen (for tests) */
int ui_card_ok(void);                /* the marked card of a group has a picture and a line about it (tests) */
const char *ui_cursor_name(void);    /* entry under the cursor: file, artist, album or title (tests) */
const char *ui_song_names(const char *path, int pos);   /* "title | artist" as lists show them (tests) */
const char *ui_cursor_title(void);   /* what a list of tracks calls it on screen (tests) */
int ui_powering_off(void);           /* 1 once auto power off has started */
const char *ui_screen(void);         /* "home", "browse", "now"... (tests) */
const char *ui_setting_row(void);    /* settings pages: "Label: value" of the row under the cursor (tests) */
const char *ui_now_path(void);       /* the track loaded, "" if none (tests) */
const char *ui_toast_text(void);     /* the toast shown now, "" if none (tests) */
void ui_say(const char *msg);         /* shows msg as a toast; "" clears it (tests) */
const char *ui_quick_row(void);      /* quick panel: "Label: value" of the row under the cursor, "" when closed (tests) */
const char *ui_now_title_line(int i); /* Now Playing's title as last drawn: line 0 or 1, "" if none (tests) */
const char *ui_now_title_note(void);        /* what stood in brackets after the title */
int ui_now_undo(void);                      /* Prev would go back to where the last song was left */
int ui_now_shift(void);                     /* pixels the name is off its place while it comes in */
int ui_now_seek_shown(void);                /* the time shows large: Next or Prev is held */
int ui_now_trail(int i);                     /* progress bar, slot 0 to 71: its height, 0 not heard yet */
int ui_now_title_scale(void);                /* 2: drawn at twice the size */
void ui_set_card_missing(int missing); /* 1: no card mounted at start; empty lists say so */
const char *ui_library_empty_text(void); /* what an empty Artists list says now (tests) */
const char *ui_now_title(void);      /* active Now Playing title (includes CUE chapter) */
int ui_playlist_len(void);           /* tracks in the play list (tests) */
void ui_browse(const char *folder);  /* opens a folder in the library (tests) */
void ui_search(const char *q);         /* opens Search with this text (tests) */
int ui_results(void);                   /* tracks the search matches */
int ui_recent_len(void);                /* tracks in Recent */
int ui_plays_of(const char *path);      /* times played, from the history */
void ui_home(int tile);                 /* opens Home on a tile, 0 = the card (tests) */
int ui_menu_open(void);              /* 1 while the Play-hold menu shows (tests) */
int ui_favorites(void);              /* number of favourites (for tests) */
int ui_queue_len(void);              /* tracks added to the play queue (for tests) */
int ui_up_next(void);                /* rows of the Queue screen: all that follows (for tests) */
int ui_up_next_path(int i, char *out, unsigned size);
const char *ui_lyric_now(void);     /* lyric line now shown, "" if none (tests) */
int ui_spec_level(int band);         /* spectrum bar 0..100 as drawn (tests) */
int ui_meter_db10(int ch, int peak);  /* meters: peak hold (1) or RMS (0), tenths of dBFS (tests) */
int ui_meter_over(int ch);            /* OVER shown for the channel (tests) */
void ui_index_wait(void);            /* waits for the card index and takes it (tests) */
int ui_cover_wait(void);             /* waits for the cover of the track now; its COVER_ state (tests) */
/* Remote control (remote.h). ui_remote applies one parsed command: 0 done,
 * -1 refused with a reason in err. ui_remote_state fills everything but
 * token, ok and err. */
int ui_remote(const rc_cmd_t *c, char *err, size_t ecap);
void ui_remote_state(rc_state_t *s);
void ui_shutdown(void);              /* saves the resume position; call before exit */
/* How long main may sleep before ui_tick is due (a pending skip). */
int ui_wait_ms(long now_ms);
void ui_track_advanced(void);        /* the engine switched to the queued track */
void ui_track_finished(void);        /* the engine ended a track: play the next */
int ui_wants_draw(void);             /* 1 when the screen needs repainting */
void ui_draw(void);
/* Screen timeout: call ui_mark(now) on every key and ui_tick(now) each loop.
 * After the timeout (default SCREEN_TIMEOUT_MS, set in Display) with no
 * key, the screen goes dark; playback goes on. */
#define SCREEN_TIMEOUT_MS 30000
void ui_mark(long now_ms);
void ui_tick(long now_ms);

#endif
