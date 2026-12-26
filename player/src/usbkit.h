/* USB Rescue & HID Action Kit (UI-independent, 100% V1-controlled).
 *
 * Drives three composite USB functions directly from the V1's 5 buttons
 * without needing a phone or unmounting the V1's microSD card:
 *   1. Subtle USB Boot-Mouse Keep-Awake Jiggler (/dev/hidg1, 4-byte reports,
 *      alternating +1/-1 px so the cursor never drifts).
 *   2. 1-Tap BIOS / Admin Key Chords & SD-Card Ducky Script Runner (/dev/hidg0,
 *      via hidkbd.h and ducky.h).
 *   3. Live Read-Only .ISO / .IMG Hot-Mounter (configfs mass_storage.0/lun.0,
 *      keeping /usr/data/mnt/sd_0 mounted and FLAC playback uninterrupted).
 *
 * On host builds (no PLAYER_DEVICE), HID mouse reports are recorded in memory
 * and sysfs writes target a caller-supplied fake root directory for testing. */
#ifndef PLAYER_USBKIT_H
#define PLAYER_USBKIT_H

#include <stddef.h>
#include <stdint.h>

#include "ducky.h"
#include "hidkbd.h"

#define USBKIT_MOUSE_REPORT_LEN 4
#define USBKIT_DEFAULT_KBD_DEV   "/dev/hidg0"
#define USBKIT_DEFAULT_MOUSE_DEV "/dev/hidg1"
#define USBKIT_MAX_IMAGES        32
#define USBKIT_MOUSE_LOG_CAP     64
#define USBKIT_DEFAULT_JIGGLE_MS 30000L

/* Mouse button bits in byte 0 of the 4-byte boot report. */
#define USBKIT_BTN_LEFT   0x01
#define USBKIT_BTN_RIGHT  0x02
#define USBKIT_BTN_MIDDLE 0x04

typedef struct {
    const char *id;
    const char *title;
    const char *subtitle;
    uint8_t     mod;
    uint8_t     key;
} usbkit_preset_t;

typedef struct {
    char               name[64];     /* e.g. "alpine-rescue.iso" */
    char               path[256];    /* full path on SD card */
    unsigned long long size_bytes;
    int                is_iso;       /* 1 = .iso (cdrom=1), 0 = .img/.bin (cdrom=0) */
} usbkit_image_t;

typedef struct {
    char     sysfs_root[256];        /* "" on V1, temp dir in host tests */
    hidkbd_t *kbd;                   /* /dev/hidg0 handle (opened on demand) */
    char     kbd_dev[64];
    int      mouse_fd;               /* /dev/hidg1 fd on device, -1 on host */
    int      mouse_open;
    char     mouse_dev[64];
    int      jiggle_on;
    long     jiggle_every_ms;
    long     last_jiggle_ms;
    int      jiggle_dir;             /* alternates +1 and -1 */
    unsigned jiggle_count;
    char     mounted_path[256];      /* currently mounted .iso/.img or "" */
    /* Host-test mouse report log */
    uint8_t  mouse_log[USBKIT_MOUSE_LOG_CAP][USBKIT_MOUSE_REPORT_LEN];
    unsigned mouse_log_n;
} usbkit_t;

void usbkit_init(usbkit_t *uk, const char *sysfs_root);
void usbkit_close(usbkit_t *uk);

/* Override device node paths before opening (NULL = defaults). */
void usbkit_set_devs(usbkit_t *uk, const char *kbd_dev, const char *mouse_dev);

/* ---- 4-byte USB HID Boot Mouse & Keep-Awake Jiggler ---- */

void usbkit_pack_mouse(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel,
                       uint8_t out[USBKIT_MOUSE_REPORT_LEN]);

int usbkit_mouse_move(usbkit_t *uk, uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel);

void usbkit_jiggler_set(usbkit_t *uk, int on, long interval_ms, long now_ms);

/* Call from main tick loop. Emits +1/-1 px nudge when due.
 * Returns 1 if a jiggle report was sent, 0 if idle, -1 on write error. */
int usbkit_tick(usbkit_t *uk, long now_ms);

/* ---- 1-Tap BIOS / Troubleshooting Key Presets & Macro Files ---- */

int usbkit_preset_count(void);
const usbkit_preset_t *usbkit_preset_get(int idx);

/* Fires one preset key chord (press + release) through /dev/hidg0. */
int usbkit_fire_preset(usbkit_t *uk, int idx);

/* Validates and executes a Ducky script file from the SD card.
 * Note: DELAY events run synchronously up to max_delay_ms per step (0 = honor all). */
int usbkit_run_script_text(usbkit_t *uk, const char *script, ducky_status_t *st);
int usbkit_run_script_file(usbkit_t *uk, const char *path, ducky_status_t *st);

/* ---- Live Read-Only .ISO / .IMG Scanner & Hot-Mounter ---- */

/* Scans `dir` for *.iso, *.img, *.raw files (sorted A-Z). Returns count. */
int usbkit_scan_images(const char *dir, usbkit_image_t *out, int max_out);

/* Hot-mounts `image_path` read-only via ConfigFS mass_storage.0/lun.0
 * (cdrom=1 for .iso, cdrom=0 for .img) without unmounting the SD card. */
int usbkit_mount_image(usbkit_t *uk, const char *image_path);

/* Hot-ejects any mounted image from mass_storage.0/lun.0. */
int usbkit_eject_image(usbkit_t *uk);

/* Reads mass_storage.0/lun.0/file into `out` ("" if empty/unmounted). */
int usbkit_read_mounted(const usbkit_t *uk, char *out, size_t cap);

/* Host test accessors for recorded 4-byte mouse reports. */
unsigned usbkit_mouse_log_count(const usbkit_t *uk);
int usbkit_mouse_log_at(const usbkit_t *uk, unsigned idx,
                        uint8_t out[USBKIT_MOUSE_REPORT_LEN]);

#endif
