/* hidrelay.c — the authenticated line processor that sits between a Wi-Fi
 * controller (a phone or a laptop on the same network) and the HID gadget.
 * hidserver.c reads lines off a TCP socket and hands each one here; this layer
 * gates them behind a shared token, feeds the accepted ones to hidctl (which
 * turns them into 8-byte boot-keyboard reports), and writes each report to the
 * gadget through hidkbd, with a hold between reports so the host does not
 * debounce the keystroke away.
 *
 * Why the hold: on macOS a press report followed immediately by the all-keys-up
 * report is dropped — the key never registers. A real USB keyboard holds each
 * key for milliseconds. hidkbd_press uses 2 ms, which proved too short against
 * a Mac; this relay holds ~24 ms (tunable) after every report, which types
 * reliably. Measured end-to-end: V1 -> Mac on 2026-12-26.
 *
 * Pure of sockets: the whole auth + feed + dead-man path is host-testable with
 * no network and no gadget. hidserver.c owns the socket; this owns the policy.
 *
 * Security: the relay starts LOCKED. The first line must be "AUTH <token>"
 * matching the token the server was started with, or the connection is told to
 * close. This is a keystroke-injection channel into whatever the V1 is plugged
 * into; the token is the only thing between the network and that host's
 * keyboard, so it is required (never empty) and a wrong one drops the link.
 */
#ifndef PLAYER_HIDRELAY_H
#define PLAYER_HIDRELAY_H

#include <stddef.h>

#include "hidkbd.h"   /* hidkbd_t, hidkbd_write_raw */
#include "hidctl.h"   /* hidctl_t, HIDCTL_REPORT_LEN */

typedef enum {
    HIDRELAY_OK = 0,     /* line handled; keep the connection open */
    HIDRELAY_CLOSE = 1,  /* drop the connection (bad/again auth, write failed) */
} hidrelay_rc;

typedef struct {
    hidkbd_t *kbd;                 /* device writer or host log; NOT owned */
    hidctl_t  ctl;                 /* parser -> relay_sink */
    unsigned  hold_us;             /* per-report hold (device build only) */
    int       authed;              /* 0 until a correct AUTH line */
    char      token[128];          /* required; "AUTH <token>" unlocks */
    hidctl_uni_t uni;              /* Unicode method for U; default HIDCTL_UNI_MAC */
    unsigned long long reports;    /* reports written since init */
} hidrelay_t;

/* Binds the relay to a writer and a token, locked. token must be non-empty on
 * the device; hold_us is the per-report hold (24000 is a good default). */
void hidrelay_init(hidrelay_t *r, hidkbd_t *kbd, const char *token, unsigned hold_us);

/* Handles one controller line (a trailing '\n' is fine, not required). Writes a
 * short NUL-terminated reply (with its own '\n') into reply[0..replen-1] when
 * replen > 0. Returns HIDRELAY_OK (keep the link) or HIDRELAY_CLOSE (drop it).
 * A parse error keeps the link (the controller learns); a failed write or a bad
 * AUTH drops it. */
hidrelay_rc hidrelay_line(hidrelay_t *r, const char *line, char *reply, size_t replen);

/* Writes one all-keys-up report, releasing anything a raw/held report left
 * down. Call when a connection ends (close, EOF or idle) so a vanished
 * controller can't leave keys stuck on the host. */
void hidrelay_release(hidrelay_t *r);

/* Re-locks the relay for a new controller: clears the authed flag and the
 * parser state but keeps the writer, token and hold. Call before serving each
 * connection. (Don't re-init from the relay's own token field — it aliases.) */
void hidrelay_reset(hidrelay_t *r);

/* Sets the Unicode-entry method the U command uses (and the runtime MODE line).
 * Kept across hidrelay_reset. */
void hidrelay_set_uni(hidrelay_t *r, hidctl_uni_t mode);

int hidrelay_is_authed(const hidrelay_t *r);

#endif
