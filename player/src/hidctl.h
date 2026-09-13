/* hidctl.c — the "drive from a phone" half of plugging the V1 into a host as
 * a USB keyboard. It turns a stream of LIVE one-line commands from a
 * controller (eventually a phone, over Wi-Fi) into USB HID boot-keyboard wire
 * reports and hands each 8-byte report to a sink.
 *
 * Pure and deterministic, like ducky.c: it talks to no hardware. The sink is
 * a callback, so the whole parse -> wire-bytes path is host-testable with no
 * device and no HID gadget. On the V1 the sink writes /dev/hidg0 (hidkbd); in
 * tests it records the reports. This is deliberate: nothing here depends on
 * the kernel's usb_f_hid gadget function existing, which is still unproven on
 * the stock firmware (see tools/device/v1-hid `probe`).
 *
 * It ships no payload. It relays only what the controller sends, to a machine
 * you are allowed to use.
 *
 * Command grammar, one per line (leading space ignored; US layout):
 *   (empty) / #...      no-op (comment)
 *   T <text>            type the literal text after the first space, one
 *                       press+release per printable char (0x20..0x7e)
 *   K <tok> [<tok>...]  press one chord then release it; tokens are modifier
 *                       names (CTRL ALT SHIFT GUI ...), key names (ENTER TAB
 *                       F5 ...) and/or single printable chars, e.g.
 *                       "K GUI r", "K CTRL ALT DELETE", "K ALT F4"
 *   R <16 hex>          send ONE raw 8-byte report verbatim, NO auto-release
 *                       (held modifiers, an explicit all-keys-up, or reports
 *                       this grammar can't spell), e.g. "R 0000000000000000"
 *   U <text>            type arbitrary Unicode (UTF-8), including Vietnamese,
 *                       via the host's Unicode input method instead of US
 *                       scancodes, so a non-US layout/IME can't mangle it.
 *                       The method depends on the host, chosen with
 *                       hidctl_set_uni: HIDCTL_UNI_MAC (hold Option, 4 hex per
 *                       UTF-16 unit; needs the "Unicode Hex Input" source) or
 *                       HIDCTL_UNI_LINUX (Ctrl+Shift+U, hex, Enter; IBus/GTK).
 *
 * A bad command emits nothing and returns an error with the reason, so the
 * controller learns instead of the host getting the wrong keys.
 */
#ifndef PLAYER_HIDCTL_H
#define PLAYER_HIDCTL_H

#include <stdint.h>

#define HIDCTL_REPORT_LEN 8

/* Receives each 8-byte wire report in order. Return 0 to continue, non-zero to
 * stop (hidctl_feed then returns that value). */
typedef int (*hidctl_sink_fn)(void *ctx, const uint8_t report[HIDCTL_REPORT_LEN]);

/* Host Unicode-entry method for the U command. */
typedef enum {
    HIDCTL_UNI_MAC   = 0,   /* macOS "Unicode Hex Input": hold Option, 4 hex */
    HIDCTL_UNI_LINUX = 1,   /* IBus/GTK: Ctrl+Shift+U, hex digits, Enter */
} hidctl_uni_t;

typedef struct {
    hidctl_sink_fn fn;
    void *ctx;
    hidctl_uni_t uni;   /* method the U command uses (default HIDCTL_UNI_MAC) */
    char err[96];   /* reason of the last parse error ("" if none yet) */
} hidctl_t;

/* Binds the sink. Call once before hidctl_feed. Sets uni to HIDCTL_UNI_MAC. */
void hidctl_init(hidctl_t *h, hidctl_sink_fn fn, void *ctx);

/* Picks the host Unicode-entry method the U command emits. */
void hidctl_set_uni(hidctl_t *h, hidctl_uni_t mode);

/* Feeds one controller command line (a trailing '\n' is fine, not required).
 * Returns:
 *    0  line handled (reports, if any, went to the sink),
 *   -1  parse error (h->err set, nothing emitted for this line),
 *   >0  the non-zero value the sink returned (emission aborted mid-line).
 */
int hidctl_feed(hidctl_t *h, const char *line);

#endif
