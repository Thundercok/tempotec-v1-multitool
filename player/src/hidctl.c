#include "hidctl.h"
#include "ducky.h"   /* hid_report_t, ducky_char_report, ducky_key_report */

#include <string.h>

#define HIDCTL_MAX_ITEMS 1024   /* reports planned from one line (U text runs ~9/char) */

void hidctl_init(hidctl_t *h, hidctl_sink_fn fn, void *ctx)
{
    if (!h)
        return;
    h->fn = fn;
    h->ctx = ctx;
    h->uni = HIDCTL_UNI_MAC;
    h->err[0] = 0;
}

void hidctl_set_uni(hidctl_t *h, hidctl_uni_t mode)
{
    if (h)
        h->uni = mode;
}

static int set_err(hidctl_t *h, const char *msg)
{
    if (h) {
        strncpy(h->err, msg, sizeof h->err - 1);
        h->err[sizeof h->err - 1] = 0;
    }
    return -1;
}

static int is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static void pack(const hid_report_t *r, uint8_t out[HIDCTL_REPORT_LEN])
{
    out[0] = r->mod;
    out[1] = 0;
    for (int i = 0; i < DUCKY_MAX_KEYS; i++)
        out[2 + i] = r->keys[i];
}

/* One planned report: a chord (press+release) or a raw report (no release). */
typedef struct {
    int raw;
    hid_report_t rep;
    uint8_t rawbytes[HIDCTL_REPORT_LEN];
} item_t;

/* Parse a "K" chord: modifier names, key names and single printable chars,
 * merged into one report. Returns 0, or -1 with h->err set. */
static int parse_chord(hidctl_t *h, const char *a, hid_report_t *out)
{
    hid_report_t combined;
    memset(&combined, 0, sizeof combined);
    int nkeys = 0, ntok = 0;

    while (*a) {
        char tok[32];
        int tl = 0;
        while (*a && !is_ws(*a)) {
            if (tl < (int)sizeof tok - 1)
                tok[tl++] = *a;
            a++;
        }
        tok[tl] = 0;
        while (is_ws(*a))
            a++;
        if (tl == 0)
            continue;
        ntok++;

        hid_report_t r;
        if (ducky_key_report(tok, &r) != 0) {
            if (!(tl == 1 && ducky_char_report((unsigned char)tok[0], &r) == 0))
                return set_err(h, "unknown key");
        }
        combined.mod |= r.mod;
        for (int i = 0; i < DUCKY_MAX_KEYS; i++) {
            if (r.keys[i]) {
                if (nkeys >= DUCKY_MAX_KEYS)
                    return set_err(h, "too many keys");
                combined.keys[nkeys++] = r.keys[i];
            }
        }
    }
    if (ntok == 0)
        return set_err(h, "K needs a key");
    if (combined.mod == 0 && nkeys == 0)
        return set_err(h, "empty chord");
    *out = combined;
    return 0;
}

/* Parse an "R" raw report: exactly 16 hex digits -> 8 bytes. */
static int parse_raw(hidctl_t *h, const char *a, uint8_t out[HIDCTL_REPORT_LEN])
{
    while (is_ws(*a))
        a++;
    int nb = 0, hi = -1;
    for (; *a && !is_ws(*a); a++) {
        int v;
        char c = *a;
        if (c >= '0' && c <= '9')       v = c - '0';
        else if (c >= 'a' && c <= 'f')  v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')  v = c - 'A' + 10;
        else                            return set_err(h, "R expects hex");
        if (hi < 0) {
            hi = v;
        } else {
            if (nb >= HIDCTL_REPORT_LEN)
                return set_err(h, "R expects 16 hex digits");
            out[nb++] = (uint8_t)((hi << 4) | v);
            hi = -1;
        }
    }
    if (hi >= 0 || nb != HIDCTL_REPORT_LEN)
        return set_err(h, "R expects 16 hex digits");
    return 0;
}

/* Appends one raw 8-byte report [mod,0,key,0..] as an item. 0 or -1 (full). */
static int push_report(item_t *items, int *ni, uint8_t mod, uint8_t key)
{
    if (*ni >= HIDCTL_MAX_ITEMS)
        return -1;
    items[*ni].raw = 1;
    uint8_t *b = items[*ni].rawbytes;
    b[0] = mod; b[1] = 0; b[2] = key;
    b[3] = b[4] = b[5] = b[6] = b[7] = 0;
    (*ni)++;
    return 0;
}

/* HID usage for a hex nibble 0..15 ('0'..'9','a'..'f'); these carry no shift. */
static uint8_t hex_usage(unsigned nib)
{
    static const char hx[] = "0123456789abcdef";
    hid_report_t r;
    if (ducky_char_report((unsigned char)hx[nib & 0xf], &r) == 0)
        return r.keys[0];
    return 0;
}

/* Decodes one UTF-8 codepoint from *pp (advances it past it). Stops at end of
 * string or a newline. Returns 1 (got cp), 0 (end), -1 (invalid UTF-8). */
static int utf8_next(const char **pp, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)*pp;
    if (*p == 0 || *p == '\n' || *p == '\r')
        return 0;
    unsigned char c = *p++;
    uint32_t v;
    int n;
    if (c < 0x80)                { v = c;        n = 0; }
    else if ((c & 0xE0) == 0xC0) { v = c & 0x1F; n = 1; }
    else if ((c & 0xF0) == 0xE0) { v = c & 0x0F; n = 2; }
    else if ((c & 0xF8) == 0xF0) { v = c & 0x07; n = 3; }
    else                         return -1;
    for (int i = 0; i < n; i++) {
        if ((*p & 0xC0) != 0x80)
            return -1;
        v = (v << 6) | (*p++ & 0x3F);
    }
    *cp = v;
    *pp = (const char *)p;
    return 1;
}

/* Emits into items[] the key sequence that enters codepoint cp through the
 * host's Unicode input method. Returns 0 or -1 (buffer full). */
static int emit_uni_cp(item_t *items, int *ni, hidctl_uni_t mode, uint32_t cp)
{
    if (mode == HIDCTL_UNI_LINUX) {
        /* IBus/GTK: tap Ctrl+Shift+U, type hex (minimal), tap Enter to commit. */
        if (push_report(items, ni, HID_MOD_LCTRL | HID_MOD_LSHIFT, 0x18) ||  /* U */
            push_report(items, ni, 0, 0))
            return -1;
        int started = 0;
        for (int sh = 28; sh >= 0; sh -= 4) {
            unsigned nib = (cp >> sh) & 0xf;
            if (!started && nib == 0 && sh != 0)
                continue;                      /* drop leading zeros, keep one */
            started = 1;
            if (push_report(items, ni, 0, hex_usage(nib)) ||
                push_report(items, ni, 0, 0))
                return -1;
        }
        if (push_report(items, ni, 0, 0x28) ||  /* Enter commits the codepoint */
            push_report(items, ni, 0, 0))
            return -1;
        return 0;
    }

    /* HIDCTL_UNI_MAC "Unicode Hex Input": hold Option, type 4 hex per UTF-16
     * code unit (a surrogate pair for astral codepoints). */
    uint16_t units[2];
    int nu;
    if (cp <= 0xFFFF) {
        units[0] = (uint16_t)cp;
        nu = 1;
    } else {
        uint32_t x = cp - 0x10000;
        units[0] = (uint16_t)(0xD800 + (x >> 10));
        units[1] = (uint16_t)(0xDC00 + (x & 0x3FF));
        nu = 2;
    }
    for (int u = 0; u < nu; u++) {
        for (int sh = 12; sh >= 0; sh -= 4) {
            unsigned nib = (units[u] >> sh) & 0xf;
            if (push_report(items, ni, HID_MOD_LALT, hex_usage(nib)) ||
                push_report(items, ni, HID_MOD_LALT, 0))   /* key up, Option still held */
                return -1;
        }
        if (push_report(items, ni, 0, 0))   /* release Option after the 4 hex */
            return -1;
    }
    return 0;
}

int hidctl_feed(hidctl_t *h, const char *line)
{
    if (!h || !h->fn)
        return set_err(h, "no sink");
    if (!line)
        return 0;

    const char *p = line;
    while (is_ws(*p))
        p++;
    if (*p == 0 || *p == '#')
        return 0;

    char cmd = *p;
    const char *q = p + 1;
    if (*q && !is_ws(*q))
        return set_err(h, "unknown command");

    item_t items[HIDCTL_MAX_ITEMS];
    int ni = 0;

    switch (cmd) {
    case 'T': case 't': {
        const char *text = (*q) ? q + 1 : q;   /* skip the one delimiter space */
        for (const char *c = text; *c && *c != '\n' && *c != '\r'; c++) {
            hid_report_t r;
            if (ducky_char_report((unsigned char)*c, &r) != 0)
                return set_err(h, "character not typable");
            if (ni >= HIDCTL_MAX_ITEMS)
                return set_err(h, "line too long");
            items[ni].raw = 0;
            items[ni].rep = r;
            ni++;
        }
        break;
    }
    case 'K': case 'k': {
        hid_report_t r;
        if (parse_chord(h, q, &r) != 0)
            return -1;
        items[ni].raw = 0;
        items[ni].rep = r;
        ni++;
        break;
    }
    case 'R': case 'r': {
        uint8_t b[HIDCTL_REPORT_LEN];
        if (parse_raw(h, q, b) != 0)
            return -1;
        items[ni].raw = 1;
        memcpy(items[ni].rawbytes, b, HIDCTL_REPORT_LEN);
        ni++;
        break;
    }
    case 'U': case 'u': {
        const char *text = (*q) ? q + 1 : q;   /* skip the one delimiter space */
        const char *c = text;
        uint32_t cp;
        int ur;
        while ((ur = utf8_next(&c, &cp)) == 1) {
            if (emit_uni_cp(items, &ni, h->uni, cp) != 0)
                return set_err(h, "line too long");
        }
        if (ur < 0)
            return set_err(h, "bad UTF-8");
        break;
    }
    default:
        return set_err(h, "unknown command");
    }

    /* Validated: emit now. A chord is press+release; a raw report is verbatim. */
    for (int i = 0; i < ni; i++) {
        int rc;
        if (items[i].raw) {
            rc = h->fn(h->ctx, items[i].rawbytes);
            if (rc)
                return rc;
        } else {
            uint8_t w[HIDCTL_REPORT_LEN];
            pack(&items[i].rep, w);
            rc = h->fn(h->ctx, w);
            if (rc)
                return rc;
            uint8_t zero[HIDCTL_REPORT_LEN] = {0};
            rc = h->fn(h->ctx, zero);
            if (rc)
                return rc;
        }
    }
    h->err[0] = 0;
    return 0;
}
