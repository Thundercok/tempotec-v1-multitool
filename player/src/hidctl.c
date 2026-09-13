#include "hidctl.h"
#include "ducky.h"   /* hid_report_t, ducky_char_report, ducky_key_report */

#include <string.h>

#define HIDCTL_MAX_ITEMS 256   /* chords planned from one line (a long T text) */

void hidctl_init(hidctl_t *h, hidctl_sink_fn fn, void *ctx)
{
    if (!h)
        return;
    h->fn = fn;
    h->ctx = ctx;
    h->err[0] = 0;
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
