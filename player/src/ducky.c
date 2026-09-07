#include "ducky.h"

#include <stddef.h>
#include <string.h>

/* ---- US-layout character map (0x20..0x7e) ---- */

/* HID usage IDs for the printable ASCII range, and whether Shift is needed.
 * Index by c - 0x20. key 0 means "no US key for this character". */
typedef struct { uint8_t key; uint8_t shift; } chmap_t;

static const chmap_t ascii_map[0x7f - 0x20] = {
    /* 0x20 */ {0x2c, 0}, /* space  */
    /* 0x21 ! */ {0x1e, 1},
    /* 0x22 " */ {0x34, 1},
    /* 0x23 # */ {0x20, 1},
    /* 0x24 $ */ {0x21, 1},
    /* 0x25 % */ {0x22, 1},
    /* 0x26 & */ {0x24, 1},
    /* 0x27 ' */ {0x34, 0},
    /* 0x28 ( */ {0x26, 1},
    /* 0x29 ) */ {0x27, 1},
    /* 0x2a * */ {0x25, 1},
    /* 0x2b + */ {0x2e, 1},
    /* 0x2c , */ {0x36, 0},
    /* 0x2d - */ {0x2d, 0},
    /* 0x2e . */ {0x37, 0},
    /* 0x2f / */ {0x38, 0},
    /* 0x30 0 */ {0x27, 0},
    /* 0x31 1 */ {0x1e, 0},
    /* 0x32 2 */ {0x1f, 0},
    /* 0x33 3 */ {0x20, 0},
    /* 0x34 4 */ {0x21, 0},
    /* 0x35 5 */ {0x22, 0},
    /* 0x36 6 */ {0x23, 0},
    /* 0x37 7 */ {0x24, 0},
    /* 0x38 8 */ {0x25, 0},
    /* 0x39 9 */ {0x26, 0},
    /* 0x3a : */ {0x33, 1},
    /* 0x3b ; */ {0x33, 0},
    /* 0x3c < */ {0x36, 1},
    /* 0x3d = */ {0x2e, 0},
    /* 0x3e > */ {0x37, 1},
    /* 0x3f ? */ {0x38, 1},
    /* 0x40 @ */ {0x1f, 1},
    /* 0x41 A */ {0x04, 1},
    /* 0x42 B */ {0x05, 1},
    /* 0x43 C */ {0x06, 1},
    /* 0x44 D */ {0x07, 1},
    /* 0x45 E */ {0x08, 1},
    /* 0x46 F */ {0x09, 1},
    /* 0x47 G */ {0x0a, 1},
    /* 0x48 H */ {0x0b, 1},
    /* 0x49 I */ {0x0c, 1},
    /* 0x4a J */ {0x0d, 1},
    /* 0x4b K */ {0x0e, 1},
    /* 0x4c L */ {0x0f, 1},
    /* 0x4d M */ {0x10, 1},
    /* 0x4e N */ {0x11, 1},
    /* 0x4f O */ {0x12, 1},
    /* 0x50 P */ {0x13, 1},
    /* 0x51 Q */ {0x14, 1},
    /* 0x52 R */ {0x15, 1},
    /* 0x53 S */ {0x16, 1},
    /* 0x54 T */ {0x17, 1},
    /* 0x55 U */ {0x18, 1},
    /* 0x56 V */ {0x19, 1},
    /* 0x57 W */ {0x1a, 1},
    /* 0x58 X */ {0x1b, 1},
    /* 0x59 Y */ {0x1c, 1},
    /* 0x5a Z */ {0x1d, 1},
    /* 0x5b [ */ {0x2f, 0},
    /* 0x5c \ */ {0x31, 0},
    /* 0x5d ] */ {0x30, 0},
    /* 0x5e ^ */ {0x23, 1},
    /* 0x5f _ */ {0x2d, 1},
    /* 0x60 ` */ {0x35, 0},
    /* 0x61 a */ {0x04, 0},
    /* 0x62 b */ {0x05, 0},
    /* 0x63 c */ {0x06, 0},
    /* 0x64 d */ {0x07, 0},
    /* 0x65 e */ {0x08, 0},
    /* 0x66 f */ {0x09, 0},
    /* 0x67 g */ {0x0a, 0},
    /* 0x68 h */ {0x0b, 0},
    /* 0x69 i */ {0x0c, 0},
    /* 0x6a j */ {0x0d, 0},
    /* 0x6b k */ {0x0e, 0},
    /* 0x6c l */ {0x0f, 0},
    /* 0x6d m */ {0x10, 0},
    /* 0x6e n */ {0x11, 0},
    /* 0x6f o */ {0x12, 0},
    /* 0x70 p */ {0x13, 0},
    /* 0x71 q */ {0x14, 0},
    /* 0x72 r */ {0x15, 0},
    /* 0x73 s */ {0x16, 0},
    /* 0x74 t */ {0x17, 0},
    /* 0x75 u */ {0x18, 0},
    /* 0x76 v */ {0x19, 0},
    /* 0x77 w */ {0x1a, 0},
    /* 0x78 x */ {0x1b, 0},
    /* 0x79 y */ {0x1c, 0},
    /* 0x7a z */ {0x1d, 0},
    /* 0x7b { */ {0x2f, 1},
    /* 0x7c | */ {0x31, 1},
    /* 0x7d } */ {0x30, 1},
    /* 0x7e ~ */ {0x35, 1},
};

int ducky_char_report(unsigned char c, hid_report_t *out)
{
    if (c < 0x20 || c > 0x7e)
        return -1;
    chmap_t m = ascii_map[c - 0x20];
    if (m.key == 0)
        return -1;
    memset(out, 0, sizeof *out);
    out->mod = m.shift ? HID_MOD_LSHIFT : 0;
    out->keys[0] = m.key;
    return 0;
}

/* ---- key / modifier names ---- */

typedef struct { const char *name; uint8_t mod; uint8_t key; } keymap_t;

static const keymap_t key_names[] = {
    /* modifiers (key 0) */
    {"CTRL", HID_MOD_LCTRL, 0}, {"CONTROL", HID_MOD_LCTRL, 0},
    {"SHIFT", HID_MOD_LSHIFT, 0},
    {"ALT", HID_MOD_LALT, 0}, {"OPTION", HID_MOD_LALT, 0},
    {"GUI", HID_MOD_LGUI, 0}, {"WINDOWS", HID_MOD_LGUI, 0},
    {"WIN", HID_MOD_LGUI, 0}, {"COMMAND", HID_MOD_LGUI, 0},
    {"META", HID_MOD_LGUI, 0},
    /* named keys */
    {"ENTER", 0, 0x28}, {"RETURN", 0, 0x28},
    {"ESC", 0, 0x29}, {"ESCAPE", 0, 0x29},
    {"BACKSPACE", 0, 0x2a}, {"BKSP", 0, 0x2a},
    {"TAB", 0, 0x2b},
    {"SPACE", 0, 0x2c},
    {"CAPSLOCK", 0, 0x39}, {"CAPS", 0, 0x39},
    {"PRINTSCREEN", 0, 0x46}, {"PRTSCN", 0, 0x46},
    {"SCROLLLOCK", 0, 0x47},
    {"PAUSE", 0, 0x48}, {"BREAK", 0, 0x48},
    {"INSERT", 0, 0x49}, {"INS", 0, 0x49},
    {"HOME", 0, 0x4a},
    {"PAGEUP", 0, 0x4b}, {"PAGEDOWN", 0, 0x4e},
    {"DELETE", 0, 0x4c}, {"DEL", 0, 0x4c},
    {"END", 0, 0x4d},
    {"RIGHT", 0, 0x4f}, {"RIGHTARROW", 0, 0x4f},
    {"LEFT", 0, 0x50}, {"LEFTARROW", 0, 0x50},
    {"DOWN", 0, 0x51}, {"DOWNARROW", 0, 0x51},
    {"UP", 0, 0x52}, {"UPARROW", 0, 0x52},
    {"NUMLOCK", 0, 0x53},
    {"MENU", 0, 0x65}, {"APP", 0, 0x65},
    {"F1", 0, 0x3a}, {"F2", 0, 0x3b}, {"F3", 0, 0x3c}, {"F4", 0, 0x3d},
    {"F5", 0, 0x3e}, {"F6", 0, 0x3f}, {"F7", 0, 0x40}, {"F8", 0, 0x41},
    {"F9", 0, 0x42}, {"F10", 0, 0x43}, {"F11", 0, 0x44}, {"F12", 0, 0x45},
};

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb)
            return 0;
    }
    return *a == 0 && *b == 0;
}

int ducky_key_report(const char *name, hid_report_t *out)
{
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < sizeof key_names / sizeof key_names[0]; i++) {
        if (ieq(name, key_names[i].name)) {
            out->mod = key_names[i].mod;
            if (key_names[i].key)
                out->keys[0] = key_names[i].key;
            return 0;
        }
    }
    /* A single printable character token (e.g. "r" in "GUI r"). */
    if (name[0] && name[1] == 0)
        return ducky_char_report((unsigned char)name[0], out);
    return -1;
}

/* ---- parsing helpers ---- */

static const char *skip_ws(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

/* Copies the first whitespace-delimited token of `s` into tok (size n).
 * Returns the pointer just past it. tok is "" at end of line. */
static const char *next_token(const char *s, char *tok, size_t n)
{
    s = skip_ws(s);
    size_t i = 0;
    while (*s && *s != ' ' && *s != '\t') {
        if (i + 1 < n)
            tok[i++] = *s;
        s++;
    }
    tok[i] = 0;
    return s;
}

/* Parses a non-negative integer from tok. Returns 0 and sets *out, or -1. */
static int parse_uint(const char *tok, unsigned max, unsigned *out)
{
    if (!tok[0])
        return -1;
    unsigned v = 0;
    for (const char *p = tok; *p; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        v = v * 10 + (unsigned)(*p - '0');
        if (v > max)
            return -1;
    }
    *out = v;
    return 0;
}

typedef struct {
    ducky_emit_fn emit;
    void *ctx;
    unsigned default_ms;
    unsigned count;
    int rc;          /* sink's non-zero return, if any */
    unsigned jitter_ms;
    uint32_t rng;
} run_ctx_t;

static int push(run_ctx_t *r, const ducky_event_t *ev)
{
    r->count++;
    int rc = r->emit(r->ctx, ev);
    if (rc)
        r->rc = rc;
    return rc;
}

static unsigned next_jitter_ms(run_ctx_t *r)
{
    if (r->jitter_ms == 0)
        return 0;
    uint32_t x = r->rng ? r->rng : 0xA341316Cu;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->rng = x;
    return (unsigned)(x % (r->jitter_ms + 1u));
}

static int emit_delay(run_ctx_t *r, unsigned ms);

static int emit_keys(run_ctx_t *r, const hid_report_t *rep)
{
    ducky_event_t ev = {0};
    ev.kind = DUCKY_EV_KEYS;
    ev.rep = *rep;
    int rc = push(r, &ev);
    if (rc || r->jitter_ms == 0)
        return rc;
    unsigned j = next_jitter_ms(r);
    return j > 0 ? emit_delay(r, j) : 0;
}

static int emit_delay(run_ctx_t *r, unsigned ms)
{
    ducky_event_t ev = {0};
    ev.kind = DUCKY_EV_DELAY;
    ev.ms = ms;
    return push(r, &ev);
}

static int fail(ducky_status_t *st, int line, const char *msg)
{
    if (st) {
        st->line = line;
        size_t i = 0;
        for (; msg[i] && i + 1 < sizeof st->msg; i++)
            st->msg[i] = msg[i];
        st->msg[i] = 0;
    }
    return -1;
}

/* Types a literal string: one press/release per character. */
static int type_string(run_ctx_t *r, const char *s, int line, ducky_status_t *st)
{
    for (; *s; s++) {
        hid_report_t rep;
        if (ducky_char_report((unsigned char)*s, &rep) != 0)
            return fail(st, line, "STRING has a character with no US key");
        int rc = emit_keys(r, &rep);
        if (rc)
            return rc;
    }
    return 0;
}

/* Builds the chord for a key line ("CTRL ALT DELETE", "GUI r", "ENTER"). */
static int key_line(run_ctx_t *r, const char *s, int line, ducky_status_t *st)
{
    hid_report_t chord = {0};
    int nkeys = 0, ntok = 0;
    char tok[48];
    s = next_token(s, tok, sizeof tok);
    while (tok[0]) {
        hid_report_t t;
        if (ducky_key_report(tok, &t) != 0)
            return fail(st, line, "unknown key or token");
        chord.mod |= t.mod;
        if (t.keys[0]) {
            if (nkeys >= DUCKY_MAX_KEYS)
                return fail(st, line, "too many keys in one chord");
            chord.keys[nkeys++] = t.keys[0];
        }
        ntok++;
        s = next_token(s, tok, sizeof tok);
    }
    if (ntok == 0)
        return 0;                 /* blank (should not reach here) */
    if (nkeys == 0 && chord.mod == 0)
        return fail(st, line, "empty key line");
    return emit_keys(r, &chord);
}

/* Command kinds, for REPEAT (which replays the previous command line). */
enum { CMD_NONE, CMD_STRING, CMD_STRINGLN, CMD_DELAY, CMD_KEYS };

/* Runs one command line (already known not to be REM/blank/DEFAULTDELAY/
 * REPEAT). `with_default` prepends the default delay for STRING/STRINGLN/KEYS.
 * Returns 0, -1 (sets st) or the sink's non-zero value. */
static int run_command(run_ctx_t *r, int kind, const char *rest, int line,
                       int with_default, ducky_status_t *st)
{
    if (kind == CMD_DELAY) {
        unsigned ms;
        if (parse_uint(skip_ws(rest), 600000u, &ms) != 0 || ms == 0)
            return fail(st, line, "DELAY wants 1..600000 ms");
        return emit_delay(r, ms);
    }
    if (with_default && r->default_ms) {
        int rc = emit_delay(r, r->default_ms);
        if (rc)
            return rc;
    }
    if (kind == CMD_STRING || kind == CMD_STRINGLN) {
        /* The text is the rest of the line after one space; keep it verbatim
         * (leading spaces past the first are part of the text). */
        const char *text = rest;
        if (*text == ' ')
            text++;
        int rc = type_string(r, text, line, st);
        if (rc)
            return rc;
        if (kind == CMD_STRINGLN) {
            hid_report_t enter = {0};
            enter.keys[0] = 0x28;
            return emit_keys(r, &enter);
        }
        return 0;
    }
    /* CMD_KEYS */
    return key_line(r, rest, line, st);
}

/* Classifies a line. Returns the command kind and, via *rest, the pointer to
 * the arguments. CMD_NONE means REM/blank/DEFAULTDELAY/REPEAT (handled by the
 * caller through *special). */
static int classify(const char *line, const char **rest, int *special)
{
    *special = 0;
    const char *s = skip_ws(line);
    if (*s == 0 || *s == '#')
        { *special = 1; return CMD_NONE; }           /* blank or # comment */
    char verb[16];
    const char *after = next_token(s, verb, sizeof verb);
    *rest = after;
    if (ieq(verb, "REM"))
        { *special = 1; return CMD_NONE; }
    if (ieq(verb, "DELAY"))
        return CMD_DELAY;
    if (ieq(verb, "DEFAULTDELAY") || ieq(verb, "DEFAULT_DELAY"))
        { *special = 2; return CMD_NONE; }           /* set default delay */
    if (ieq(verb, "REPEAT"))
        { *special = 3; return CMD_NONE; }           /* repeat previous */
    if (ieq(verb, "STRING"))
        { *rest = after; return CMD_STRING; }
    if (ieq(verb, "STRINGLN"))
        { *rest = after; return CMD_STRINGLN; }
    *rest = s;                                        /* a key line: whole line */
    return CMD_KEYS;
}

int ducky_run_opts(const char *script, const ducky_opts_t *opts,
                   ducky_emit_fn emit, void *ctx, ducky_status_t *st)
{
    if (st) { st->msg[0] = 0; st->line = 0; st->events = 0; }
    if (!script || !emit)
        return fail(st, 0, "no script or sink");

    unsigned jms = opts ? opts->jitter_ms : 0u;
    if (jms > 500u)
        jms = 500u;
    uint32_t seed = (opts && opts->seed) ? opts->seed : 0x51A7F00Du;
    run_ctx_t r = {emit, ctx, 0, 0, 0, jms, seed};

    /* The previous command line, kept for REPEAT. */
    char prev_line[1024];
    int prev_kind = CMD_NONE;
    prev_line[0] = 0;

    const char *p = script;
    int lineno = 0;
    char line[1024];

    while (*p) {
        /* Read one line (up to \n), strip a trailing \r. */
        size_t i = 0;
        while (*p && *p != '\n') {
            if (i + 1 < sizeof line)
                line[i++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        if (i > 0 && line[i - 1] == '\r')
            i--;
        line[i] = 0;
        lineno++;

        const char *rest = "";
        int special = 0;
        int kind = classify(line, &rest, &special);

        if (special == 1)
            continue;                                 /* REM / blank */
        if (special == 2) {                            /* DEFAULTDELAY */
            unsigned ms;
            if (parse_uint(skip_ws(rest), 600000u, &ms) != 0)
                return fail(st, lineno, "DEFAULTDELAY wants 0..600000 ms");
            r.default_ms = ms;
            continue;
        }
        if (special == 3) {                            /* REPEAT n */
            unsigned n;
            if (parse_uint(skip_ws(rest), 10000u, &n) != 0 || n == 0)
                return fail(st, lineno, "REPEAT wants 1..10000");
            if (prev_kind == CMD_NONE)
                return fail(st, lineno, "REPEAT with no previous command");
            const char *prest = "";
            int pspecial = 0;
            for (unsigned k = 0; k < n; k++) {
                int pk = classify(prev_line, &prest, &pspecial);
                int rc = run_command(&r, pk, prest, lineno, 1, st);
                if (rc)
                    return rc < 0 ? rc : rc;          /* error or sink abort */
            }
            continue;
        }

        int rc = run_command(&r, kind, rest, lineno, 1, st);
        if (rc) {
            if (st) st->events = r.count;
            return rc < 0 ? -1 : rc;
        }
        /* Remember this line for REPEAT. */
        memcpy(prev_line, line, i + 1);
        prev_kind = kind;
    }

    if (st) st->events = r.count;
    return 0;
}

int ducky_run(const char *script, ducky_emit_fn emit, void *ctx, ducky_status_t *st)
{
    return ducky_run_opts(script, NULL, emit, ctx, st);
}

static int validate_sink(void *ctx, const ducky_event_t *ev)
{
    ducky_summary_t *sum = (ducky_summary_t *)ctx;
    if (ev->kind == DUCKY_EV_KEYS)
        sum->chords++;
    else if (ev->kind == DUCKY_EV_DELAY)
        sum->total_ms += ev->ms;
    return 0;
}

int ducky_validate(const char *script, ducky_summary_t *out)
{
    ducky_summary_t tmp;
    memset(&tmp, 0, sizeof tmp);
    if (!script) {
        if (out) {
            memset(out, 0, sizeof *out);
            fail(&out->status, 0, "no script");
        }
        return -1;
    }
    /* Count total & active lines independently so dry-run preview is accurate. */
    const char *p = script;
    char line[1024];
    while (*p) {
        size_t i = 0;
        while (*p && *p != '\n') {
            if (i + 1 < sizeof line)
                line[i++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        if (i > 0 && line[i - 1] == '\r')
            i--;
        line[i] = 0;
        tmp.lines++;
        const char *rest = "";
        int special = 0;
        (void)classify(line, &rest, &special);
        if (special != 1)
            tmp.commands++;
    }
    int rc = ducky_run_opts(script, NULL, validate_sink, &tmp, &tmp.status);
    if (out)
        *out = tmp;
    return rc == 0 ? 0 : -1;
}
