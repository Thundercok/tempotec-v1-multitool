/* The V1 watching itself and what is around it: feeds the four engines with
 * what really happens on the machine, and keeps their files.
 *
 *   blackbox.h   CPU, memory and battery once a minute; Wi-Fi, Bluetooth, USB
 *                and boot events; sound breaks and crashes from faults.log
 *   wifiradar.h  every Wi-Fi scan that finishes, whoever asked for it
 *   usbfp.h      every USB device plugged into the V1
 *   fieldlog.h   the notebook: places, notes, snapshots of the air
 *
 * No screens here. It never starts a scan and never turns a radio on. All of
 * it runs on the player's main thread, so the getters may be read from a draw
 * function. State files are in the settings folder; the card is written only
 * by diag_export(). Without a screen: player --ctl help. */
#ifndef PLAYER_DIAG_H
#define PLAYER_DIAG_H

#include <stddef.h>

#include "blackbox.h"
#include "fieldlog.h"
#include "usbfp.h"
#include "wifiradar.h"

/* sysroot: "" on the V1, a made-up tree in tests. Call when Home is up: the
 * time since the kernel started is then the boot time. */
void diag_init(const char *sysroot, long now_ms);
/* Call every round of the main loop; it looks at the machine every two seconds. */
void diag_tick(long now_ms);
/* Writes what is not on flash yet. */
void diag_shutdown(void);

/* The notebook. A place starts a new session; a note or a snapshot without
 * one starts "Here". 0, or -1 with the reason in err. */
int diag_place(const char *name, char *err, size_t cap);
int diag_note(const char *text, char *err, size_t cap);
/* The last Wi-Fi scan, and `ble` when the Bluetooth radar is open (or NULL). */
int diag_snap(const blescan_t *ble, char *err, size_t cap);
/* This session (JSON, CSV) and the black box (JSON), into a folder. */
int diag_export(const char *dir, char *err, size_t cap);
/* All sessions, newest first. */
int diag_sessions(fl_session_meta_t *out, int max_out);
/* "Cafe, 3 entries", "" when no session is open. */
void diag_session_text(char *out, size_t cap);

/* What the engines know now, as JSON. */
int diag_report(const char *path);

const blackbox_t *diag_blackbox(void);
const wifiradar_t *diag_radar(void);
const usbfp_db_t *diag_usb_known(void);
/* The device that is plugged in, or was last. 0 when there was none. */
int diag_usb_last(usbfp_verdict_t *v, usbfp_terminal_t *term);
const fl_session_t *diag_session(void);          /* NULL when none is open */
void diag_observatory(unsigned fact, bb_observatory_t *out);

#endif
