#include "keysafe.h"

#include <stdio.h>
#include <string.h>

#include "toolbox.h"

void ks_wipe(void *p, size_t n)
{
    volatile uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

/* ---- The text ---- */

static void put(char *out, size_t cap, const char *s, size_t n)
{
    while (n && (*s == ' ' || *s == '\r'))
        s++, n--;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\r'))
        n--;
    if (n >= cap)
        n = cap - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

/* Splits one line at tabs or " | ". A password may hold a "|" without spaces. */
static int fields(const char *l, size_t n, const char *f[6], size_t len[6])
{
    int k = 0;
    size_t from = 0;
    for (size_t i = 0; i <= n && k < 6; i++) {
        int tab = i < n && l[i] == '\t';
        int bar = i + 1 < n && l[i] == '|' && i > 0 && l[i - 1] == ' ' && l[i + 1] == ' ';
        int last = i == n || (l[i] == '|' && i + 1 == n);
        if (!tab && !bar && !last)
            continue;
        f[k] = l + from;
        len[k++] = i - from;
        from = i + 1;
        if (last)
            break;
    }
    return k;
}

int ks_parse(const char *text, int codes_only, ks_entry_t *out, int n, int max)
{
    int was = n;
    if (codes_only) {                  /* vault.txt, otpauth:// links too */
        static v1_vault_entry_t v[V1_VAULT_MAX_ENTRIES];
        int m = v1_vault_parse(text, v, V1_VAULT_MAX_ENTRIES);
        for (int i = 0; i < m && n < max; i++, n++) {
            memset(&out[n], 0, sizeof out[n]);
            snprintf(out[n].name, sizeof out[n].name, "%s", v[i].label);
            snprintf(out[n].secret, sizeof out[n].secret, "%s", v[i].b32_secret);
        }
        ks_wipe(v, sizeof v);
        return n - was;
    }
    while (*text && n < max) {
        size_t len = strcspn(text, "\n");
        const char *f[6];
        size_t fl[6];
        size_t lead = strspn(text, " \t");
        int k = len && text[lead < len ? lead : 0] != '#' ? fields(text, len, f, fl) : 0;
        if (k >= 2) {
            ks_entry_t *e = &out[n];
            memset(e, 0, sizeof *e);
            put(e->name, sizeof e->name, f[0], fl[0]);
            put(e->user, sizeof e->user, f[1], fl[1]);
            if (k > 2)
                put(e->pass, sizeof e->pass, f[2], fl[2]);
            if (k > 3)
                put(e->secret, sizeof e->secret, f[3], fl[3]);
            if (k > 4)
                put(e->steps, sizeof e->steps, f[4], fl[4]);
            if (e->name[0] && (e->user[0] || e->pass[0] || e->secret[0] || e->steps[0]))
                n++;
        }
        text += len;
        if (*text)
            text++;
    }
    return n - was;
}

static int unhex(const char *h, size_t n, uint8_t *out, size_t cap)
{
    if (n % 2 || n / 2 > cap)
        return -1;
    for (size_t i = 0; i < n; i++) {
        int c = h[i], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0)
            return -1;
        out[i / 2] = (uint8_t)(i % 2 ? out[i / 2] << 4 | v : v);
    }
    return (int)(n / 2);
}

int ks_pk_parse(const char *text, ks_pk_t *out, int max)
{
    int n = 0;
    for (; *text && n < max; text += *text == '\n') {
        size_t len = strcspn(text, "\n"), from = 0, fl[7];
        const char *f[7];
        int k = 0;
        if (len > 3 && memcmp(text, "#pk\t", 4) == 0) {
            for (size_t i = 0; i <= len && k < 7; i++)
                if (i == len || text[i] == '\t')
                    f[k] = text + from, fl[k++] = i - from, from = i + 1;
            ks_pk_t *p = &out[n];
            memset(p, 0, sizeof *p);
            if (k == 7) {
                snprintf(p->site, sizeof p->site, "%.*s", (int)fl[1], f[1]);
                snprintf(p->user, sizeof p->user, "%.*s", (int)fl[2], f[2]);
                snprintf(p->shown, sizeof p->shown, "%.*s", (int)fl[3], f[3]);
                p->uid_n = unhex(f[4], fl[4], p->uid, sizeof p->uid);
                n += p->uid_n >= 0 && unhex(f[5], fl[5], p->id, sizeof p->id) == KS_PK_ID &&
                     unhex(f[6], fl[6], p->key, sizeof p->key) == 32;
            }
        }
        text += len;
    }
    return n;
}

int ks_pk_format(const ks_pk_t *p, int n, char *out, size_t cap)
{
    size_t at = 0;
    if (cap)
        out[0] = '\0';
    for (int i = 0; i < n; i++, p++) {
        int w = snprintf(out + at, cap - at, "#pk\t%s\t%s\t%s\t", p->site, p->user, p->shown);
        if (w < 0 || (size_t)w + 2 * (64 + 32 + 32) + 4 >= cap - at)
            return -1;
        at += (size_t)w;
        for (int k = 0; k < p->uid_n; k++)
            at += (size_t)sprintf(out + at, "%02x", p->uid[k]);
        out[at++] = '\t';
        for (int k = 0; k < KS_PK_ID; k++)
            at += (size_t)sprintf(out + at, "%02x", p->id[k]);
        out[at++] = '\t';
        for (int k = 0; k < 32; k++)
            at += (size_t)sprintf(out + at, "%02x", p->key[k]);
        out[at++] = '\n';
        out[at] = '\0';
    }
    return (int)at;
}

int ks_format(const ks_entry_t *e, int n, char *out, size_t cap)
{
    size_t at = 0;
    if (cap)
        out[0] = '\0';
    for (int i = 0; i < n; i++) {
        int w = snprintf(out + at, cap - at, "%s\t%s\t%s\t%s\t%s\n", e[i].name, e[i].user, e[i].pass, e[i].secret, e[i].steps);
        if (w < 0 || (size_t)w >= cap - at)
            return -1;
        at += (size_t)w;
    }
    return (int)at;
}

/* ---- Typing ---- */

static const char *plan(const ks_entry_t *e)
{
    int up = e->user[0] || e->pass[0];
    if (e->steps[0])
        return e->steps;
    if (!up)
        return "{code}";
    if (!e->user[0])
        return e->secret[0] ? "{pass}{enter};{code}{enter}" : "{pass}{enter}";
    if (!e->pass[0])
        return e->secret[0] ? "{user}{enter};{code}{enter}" : "{user}{enter}";
    return e->secret[0] ? "{user}{tab}{pass}{enter};{code}{enter}" : "{user}{tab}{pass}{enter}";
}

int ks_steps(const ks_entry_t *e)
{
    int n = 1;
    for (const char *p = plan(e); *p; p++)
        n += *p == ';' && p[1];
    return n;
}

static const char *step_text(const ks_entry_t *e, int step, size_t *n)
{
    const char *p = plan(e);
    for (; step > 0 && *p; p++)
        step -= *p == ';';
    while (*p == ' ')
        p++;
    *n = strcspn(p, ";");
    return p;
}

static int holds(const char *p, size_t n, const char *what)
{
    size_t w = strlen(what);
    for (size_t i = 0; i + w <= n; i++)
        if (memcmp(p + i, what, w) == 0)
            return 1;
    return 0;
}

int ks_needs_code(const ks_entry_t *e, int step)
{
    size_t n;
    const char *p = step_text(e, step, &n);
    return holds(p, n, "{code}");
}

void ks_step_name(const ks_entry_t *e, int step, char *out, size_t cap)
{
    size_t n;
    const char *p = step_text(e, step, &n);
    int u = holds(p, n, "{user}"), w = holds(p, n, "{pass}"), c = holds(p, n, "{code}");
    if (u && w)
        snprintf(out, cap, "User and password%s", c ? ", code" : "");
    else if (w)
        snprintf(out, cap, c ? "Password and code" : "Password");
    else if (c)
        snprintf(out, cap, "The code");
    else if (u && n <= 13)
        snprintf(out, cap, "User name");
    else
        snprintf(out, cap, "%.*s", (int)strcspn(p, "{;"), p);
}

static int type_text(const char *s, ducky_emit_fn emit, void *ctx, int dry)
{
    ducky_event_t ev = {DUCKY_EV_KEYS, {0, {0}}, 0};
    for (; *s; s++) {
        if (ducky_char_report((unsigned char)*s, &ev.rep) != 0)
            return -1;
        if (!dry && emit(ctx, &ev) != 0)
            return 1;
    }
    return 0;
}

static int type_pass(const ks_entry_t *e, int step, const char *code, ducky_emit_fn emit, void *ctx, int dry)
{
    size_t n;
    const char *p = step_text(e, step, &n), *end = p + n;
    while (p < end) {
        ducky_event_t ev = {DUCKY_EV_KEYS, {0, {0}}, 0};
        const char *v = NULL;
        int rc = 0;
        if (*p == '{') {
            static const char *const word[] = {"{user}", "{pass}", "{code}", "{tab}", "{enter}", "{wait}"};
            int w = 0;
            while (w < 6 && strncmp(p, word[w], strlen(word[w])) != 0)
                w++;
            if (w == 6)
                return -1;
            p += strlen(word[w]);
            v = w == 0 ? e->user : w == 1 ? e->pass : w == 2 ? code : NULL;
            if (v) {
                rc = type_text(v, emit, ctx, dry);
            } else {
                if (w == 5) {
                    ev.kind = DUCKY_EV_DELAY;
                    ev.ms = 500;
                } else if (ducky_key_report(w == 3 ? "TAB" : "ENTER", &ev.rep) != 0) {
                    return -1;
                }
                rc = !dry && emit(ctx, &ev) != 0;
            }
        } else {
            char one[2] = {*p++, 0};
            rc = type_text(one, emit, ctx, dry);
        }
        if (rc)
            return rc;
    }
    return 0;
}

int ks_type(const ks_entry_t *e, int step, int code, ducky_emit_fn emit, void *ctx)
{
    char c[8];
    if (step < 0 || step >= ks_steps(e) || (code < 0 && ks_needs_code(e, step)))
        return -1;
    snprintf(c, sizeof c, "%06d", code < 0 ? 0 : code % 1000000);
    if (type_pass(e, step, c, emit, ctx, 1) != 0)      /* half a password is worse than none */
        return -1;
    int rc = type_pass(e, step, c, emit, ctx, 0);
    ks_wipe(c, sizeof c);
    return rc;
}

/* ---- The safe ---- */

void ks_hmac(const uint8_t *key, size_t kn, const uint8_t *a, size_t an, const uint8_t *b, size_t bn, uint8_t out[32])
{
    uint8_t k[64] = {0}, pad[64], in[32];
    v1_sha256_ctx_t c;
    if (kn > 64)
        v1_sha256(key, kn, k);
    else
        memcpy(k, key, kn);
    for (int i = 0; i < 64; i++)
        pad[i] = k[i] ^ 0x36;
    v1_sha256_init(&c);
    v1_sha256_update(&c, pad, 64);
    v1_sha256_update(&c, a, an);
    if (bn)
        v1_sha256_update(&c, b, bn);
    v1_sha256_final(&c, in);
    for (int i = 0; i < 64; i++)
        pad[i] = k[i] ^ 0x5c;
    v1_sha256_init(&c);
    v1_sha256_update(&c, pad, 64);
    v1_sha256_update(&c, in, 32);
    v1_sha256_final(&c, out);
    ks_wipe(k, sizeof k);
    ks_wipe(pad, sizeof pad);
}

/* The key's own half of an HMAC is the same every time: hashed once and kept, which
 * leaves two blocks a round instead of four. */
static void half(const uint8_t k[64], uint8_t x, v1_sha256_ctx_t *c)
{
    uint8_t pad[64];
    for (int i = 0; i < 64; i++)
        pad[i] = k[i] ^ x;
    v1_sha256_init(c);
    v1_sha256_update(c, pad, 64);
    ks_wipe(pad, sizeof pad);
}

void ks_pbkdf2(const char *pass, const uint8_t *salt, size_t sn, unsigned iter, uint8_t *out, size_t n)
{
    size_t pn = strlen(pass);
    uint8_t key[64] = {0};
    v1_sha256_ctx_t in, ou, c;
    if (pn > 64)
        v1_sha256((const uint8_t *)pass, pn, key);
    else
        memcpy(key, pass, pn);
    half(key, 0x36, &in);
    half(key, 0x5c, &ou);
    for (uint32_t blk = 1; n; blk++) {
        uint8_t u[32], t[32], be[4] = {(uint8_t)(blk >> 24), (uint8_t)(blk >> 16), (uint8_t)(blk >> 8), (uint8_t)blk};
        ks_hmac((const uint8_t *)pass, pn, salt, sn, be, 4, u);
        memcpy(t, u, 32);
        for (unsigned i = 1; i < iter; i++) {
            c = in;
            v1_sha256_update(&c, u, 32);
            v1_sha256_final(&c, u);
            c = ou;
            v1_sha256_update(&c, u, 32);
            v1_sha256_final(&c, u);
            for (int k = 0; k < 32; k++)
                t[k] ^= u[k];
        }
        size_t m = n < 32 ? n : 32;
        memcpy(out, t, m);
        out += m;
        n -= m;
        ks_wipe(t, sizeof t);
        ks_wipe(u, sizeof u);
    }
    ks_wipe(key, sizeof key);
    ks_wipe(&in, sizeof in);
    ks_wipe(&ou, sizeof ou);
    ks_wipe(&c, sizeof c);
}

static uint32_t rd(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

#define ROT(v, n) ((v) << (n) | (v) >> (32 - (n)))
#define QR(a, b, c, d) (a += b, d = ROT(d ^ a, 16), c += d, b = ROT(b ^ c, 12), a += b, d = ROT(d ^ a, 8), c += d, b = ROT(b ^ c, 7))

/* RFC 8439 */
void ks_chacha20(const uint8_t key[32], uint32_t ctr, const uint8_t nonce[12], uint8_t *b, size_t n)
{
    uint32_t s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574}, x[16];
    for (int i = 0; i < 8; i++)
        s[4 + i] = rd(key + 4 * i);
    for (int i = 0; i < 3; i++)
        s[13 + i] = rd(nonce + 4 * i);
    for (; n; ctr++) {
        uint8_t k[64];
        s[12] = ctr;
        memcpy(x, s, sizeof x);
        for (int i = 0; i < 10; i++) {
            QR(x[0], x[4], x[8], x[12]);
            QR(x[1], x[5], x[9], x[13]);
            QR(x[2], x[6], x[10], x[14]);
            QR(x[3], x[7], x[11], x[15]);
            QR(x[0], x[5], x[10], x[15]);
            QR(x[1], x[6], x[11], x[12]);
            QR(x[2], x[7], x[8], x[13]);
            QR(x[3], x[4], x[9], x[14]);
        }
        for (int i = 0; i < 16; i++)
            wr(k + 4 * i, x[i] + s[i]);
        size_t m = n < 64 ? n : 64;
        for (size_t i = 0; i < m; i++)
            b[i] ^= k[i];
        b += m;
        n -= m;
        ks_wipe(k, sizeof k);
    }
    ks_wipe(s, sizeof s);
    ks_wipe(x, sizeof x);
}

/* "V1K1", iterations, salt 16, nonce 12, length, the text, HMAC 32 */
#define HEAD 36

size_t ks_seal(const char *text, size_t n, const char *knock, unsigned iter, const uint8_t rnd[28], uint8_t *out)
{
    uint8_t k[64];
    memcpy(out, "V1K1", 4);
    wr(out + 4, iter);
    memcpy(out + 8, rnd, 28);
    ks_pbkdf2(knock, out + 8, 16, iter, k, sizeof k);
    memcpy(out + HEAD, text, n);
    ks_chacha20(k, 1, out + 24, out + HEAD, n);
    ks_hmac(k + 32, 32, out, HEAD + n, NULL, 0, out + HEAD + n);
    ks_wipe(k, sizeof k);
    return n + KS_OVER;
}

int ks_open(const uint8_t *safe, size_t n, const char *knock, char *out, size_t cap)
{
    uint8_t k[64], mac[32], bad = 0;
    if (n < KS_OVER || memcmp(safe, "V1K1", 4) != 0 || n - KS_OVER >= cap)
        return -1;
    unsigned iter = rd(safe + 4);
    size_t len = n - KS_OVER;
    if (iter < 1 || iter > 1000000)
        return -1;
    ks_pbkdf2(knock, safe + 8, 16, iter, k, sizeof k);
    ks_hmac(k + 32, 32, safe, HEAD + len, NULL, 0, mac);
    for (int i = 0; i < 32; i++)
        bad |= mac[i] ^ safe[HEAD + len + (size_t)i];
    if (!bad) {
        memcpy(out, safe + HEAD, len);
        ks_chacha20(k, 1, safe + 24, (uint8_t *)out, len);
        out[len] = '\0';
    }
    ks_wipe(k, sizeof k);
    return bad ? -1 : (int)len;
}

unsigned ks_wait_s(int wrong)
{
    if (wrong < 4)
        return 0;
    return wrong > 10 ? 3600 : 30u << (wrong - 4);     /* 30 s, 1 min, 2 ... 32 min, 1 h */
}
