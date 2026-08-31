/* hidkbd.c — writes USB HID boot-keyboard reports to the gadget's /dev/hidgN
 * node. The Ducky engine (ducky.c) turns a script into chords; this layer puts
 * each chord on the wire as the standard 8-byte boot report and releases it.
 *
 * The 8-byte boot keyboard report (USB HID 1.11, Appendix B.1) is:
 *   byte 0   modifier bitmap (LCTRL=0x01 LSHIFT=0x02 LALT=0x04 LGUI=0x08 ...)
 *   byte 1   reserved (0)
 *   byte 2.. up to 6 key usage IDs, 0 in unused slots
 * A keystroke is this report followed by an all-zero report (the release).
 *
 * This layer does NOT create the gadget. On the V1 the USB HID function
 * (usb_f_hid / g_hid) and its bind to the single UDC are set up by the
 * tools/device/v1-hid script, exactly as mass storage is by v1-usbdisk; here
 * we only open the resulting char device. If the gadget was not created (for
 * instance the kernel lacks usb_f_hid), the open fails and the caller reports
 * it — nothing is faked.
 *
 * On a host build (no PLAYER_DEVICE) there is no gadget: every report is
 * recorded in memory so the ducky -> wire-bytes pipeline is testable with no
 * hardware. Not thread-safe. */
#ifndef PLAYER_HIDKBD_H
#define PLAYER_HIDKBD_H

#include <stdint.h>

#include "ducky.h"   /* hid_report_t */

#define HIDKBD_REPORT_LEN 8
#define HIDKBD_DEFAULT_DEV "/dev/hidg0"

typedef struct hidkbd hidkbd_t;

/* Opens the HID endpoint. dev_path NULL/"" means HIDKBD_DEFAULT_DEV on device.
 * Returns NULL if the gadget node can't be opened (device) or memory runs out.
 * On a host build it never touches hardware and only fails on OOM. */
hidkbd_t *hidkbd_open(const char *dev_path);

/* Presses one chord then releases it (two 8-byte reports on the wire).
 * Returns 0, or -1 if a write failed (e.g. the host detached the gadget). */
int hidkbd_press(hidkbd_t *k, const hid_report_t *rep);

/* Writes one raw 8-byte report with no automatic release (for held chords or
 * an explicit release of all keys). Returns 0 or -1. */
int hidkbd_write_raw(hidkbd_t *k, const uint8_t report[HIDKBD_REPORT_LEN]);

void hidkbd_close(hidkbd_t *k);

/* Packs a chord into the 8-byte boot report. Never fails. */
void hidkbd_pack(const hid_report_t *rep, uint8_t out[HIDKBD_REPORT_LEN]);

/* ---- host test accessors (every report written, press and release) ---- */
unsigned hidkbd_log_count(const hidkbd_t *k);
/* Copies the i-th recorded report (8 bytes) to out. 0 on success, -1 if i is
 * out of range or this build keeps no log (device build). */
int hidkbd_log_at(const hidkbd_t *k, unsigned i, uint8_t out[HIDKBD_REPORT_LEN]);

#endif
