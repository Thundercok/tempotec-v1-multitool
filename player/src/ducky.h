/* Ducky-script -> USB HID keyboard events.
 *
 * Pure and deterministic: it turns a script (text the user wrote and keeps on
 * the card) into a stream of key chords and delays. It does NOT talk to any
 * hardware; hidkbd.c writes the reports to the HID gadget. This split keeps
 * the parser host-testable with no device.
 *
 * It carries no built-in payload. The engine only runs what a script says,
 * and the only scripts shipped with it are the harmless examples in
 * tools/ducky-examples (open an editor, type "hello").
 *
 * Supported (US layout), one command a line:
 *   REM / #            comment, ignored
 *   DELAY ms           wait ms (1..600000)
 *   DEFAULTDELAY ms    wait ms before every later command (DEFAULT_DELAY too)
 *   STRING text        type the literal text (the rest of the line)
 *   STRINGLN text      type the text, then Enter
 *   REPEAT n           run the previous command line n more times (1..10000)
 *   a key line         one or more tokens: modifier names (CTRL/CONTROL, ALT,
 *                      SHIFT, GUI/WINDOWS/COMMAND/META) and/or key names
 *                      (ENTER RETURN ESC ESCAPE TAB SPACE BACKSPACE DELETE DEL
 *                      INSERT HOME END PAGEUP PAGEDOWN UP DOWN LEFT RIGHT
 *                      CAPSLOCK PRINTSCREEN MENU APP PAUSE SCROLLLOCK NUMLOCK
 *                      F1..F12) or a single printable character.
 *                      e.g. "GUI r", "CTRL ALT DELETE", "ALT F4".
 *
 * A key chord is pressed and then released (hidkbd sends the release). A
 * STRING is one press/release per character. Unmappable input is an error
 * with the line number, so a bad script stops instead of doing the wrong
 * thing. */
#ifndef PLAYER_DUCKY_H
#define PLAYER_DUCKY_H

#include <stdint.h>

/* HID modifier bits (left side). */
#define HID_MOD_LCTRL  0x01
#define HID_MOD_LSHIFT 0x02
#define HID_MOD_LALT   0x04
#define HID_MOD_LGUI   0x08

#define DUCKY_MAX_KEYS 6   /* boot keyboard: up to 6 keys at once */

/* One chord: modifier bits and up to 6 usage IDs (0 = unused slot). */
typedef struct {
    uint8_t mod;
    uint8_t keys[DUCKY_MAX_KEYS];
} hid_report_t;

typedef enum { DUCKY_EV_KEYS, DUCKY_EV_DELAY } ducky_ev_kind_t;

typedef struct {
    ducky_ev_kind_t kind;
    hid_report_t rep;   /* KEYS: the chord to press then release */
    unsigned ms;        /* DELAY: milliseconds to wait */
} ducky_event_t;

/* Called for each event in order. Return 0 to go on, non-zero to stop the run
 * (ducky_run then returns that value). */
typedef int (*ducky_emit_fn)(void *ctx, const ducky_event_t *ev);

typedef struct {
    char msg[96];   /* "" on success, else a short reason */
    int line;       /* 1-based line of the error, 0 if none */
    unsigned events;/* events emitted before stopping */
} ducky_status_t;

typedef struct {
    unsigned jitter_ms; /* optional deterministic +/- keystroke jitter (0 = disabled, max 500) */
    uint32_t seed;      /* PRNG seed for deterministic jitter */
} ducky_opts_t;

typedef struct {
    unsigned lines;       /* total script lines */
    unsigned commands;    /* active command lines (excluding REM/blank) */
    unsigned chords;      /* total HID key chords */
    unsigned total_ms;    /* estimated total delay duration in ms */
    ducky_status_t status;
} ducky_summary_t;

/* Parses `script` and calls `emit` for each event. Returns:
 *    0  whole script emitted,
 *   -1  parse error (st->msg and st->line set),
 *   >0  the non-zero value the sink returned (aborted).
 * st may be NULL. */
int ducky_run(const char *script, ducky_emit_fn emit, void *ctx, ducky_status_t *st);

/* Extended runner with optional keystroke jitter (`opts` may be NULL). */
int ducky_run_opts(const char *script, const ducky_opts_t *opts,
                   ducky_emit_fn emit, void *ctx, ducky_status_t *st);

/* Dry-run syntax validator: checks `script` without emitting hardware reports,
 * populating `out` with line/chord counts, estimated runtime, and error detail.
 * Returns 0 if valid, -1 on syntax error. */
int ducky_validate(const char *script, ducky_summary_t *out);

/* One printable character (0x20..0x7e, US layout) -> chord. 0 on success,
 * -1 if the character has no US key. */
int ducky_char_report(unsigned char c, hid_report_t *out);

/* A key name (case-insensitive, e.g. "ENTER", "F5", "GUI") -> chord (a
 * modifier name sets only the matching mod bit). 0 on success, -1 if unknown. */
int ducky_key_report(const char *name, hid_report_t *out);

#endif
