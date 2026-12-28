#include "ctap.h"

#include <stdio.h>
#include <string.h>

#include "p256.h"
#include "toolbox.h"

enum { E_OK = 0, E_CMD = 0x01, E_CBOR = 0x12, E_MISSING = 0x14, E_EXCLUDED = 0x19, E_ALG = 0x26, E_DENIED = 0x27,
       E_FULL = 0x28, E_OPTION = 0x2b, E_CANCEL = 0x2d, E_NONE = 0x2e, E_TIMEOUT = 0x2f, E_NOT_ALLOWED = 0x30,
       E_PIN_AUTH = 0x33, E_PIN_NOT_SET = 0x35 };

/* This model's number: made up once, the same on every V1. */
static const uint8_t AAGUID[16] = {0x54, 0x45, 0x4d, 0x50, 0x4f, 0x56, 0x31, 0x00, 0x8a, 0x2c, 0x7e, 0x15, 0x60, 0x5b, 0x3f, 0x91};

/* ---- CBOR, the little of it that is used ---- */

typedef struct { const uint8_t *p, *end; int bad; } rd_t;
enum { T_UINT, T_NEG, T_BYTES, T_TEXT, T_ARRAY, T_MAP, T_TAG, T_SIMPLE };

/* The next item's kind; *v its number, length or count. Bytes and text: r->p is at them. */
static int head(rd_t *r, uint64_t *v)
{
    if (r->bad || r->p >= r->end)
        return r->bad = 1, -1;
    int b = *r->p++, k = b & 31;
    *v = (uint64_t)k;
    if (k >= 24) {
        int n = k <= 27 ? 1 << (k - 24) : 0;
        if (!n || r->end - r->p < n)
            return r->bad = 1, -1;
        for (*v = 0; n; n--)
            *v = *v << 8 | *r->p++;
    }
    if ((b >> 5 == T_BYTES || b >> 5 == T_TEXT) && *v > (uint64_t)(r->end - r->p))
        return r->bad = 1, -1;
    if ((b >> 5 == T_ARRAY || b >> 5 == T_MAP) && *v > 64)
        return r->bad = 1, -1;
    return b >> 5;
}

static void skip(rd_t *r, int depth)
{
    uint64_t v;
    int t = head(r, &v);
    if (t == T_BYTES || t == T_TEXT)
        r->p += v;
    else if ((t == T_ARRAY || t == T_MAP) && depth < 6)
        for (v *= t == T_MAP ? 2 : 1; v && !r->bad; v--)
            skip(r, depth + 1);
    else if (t == T_TAG || t == T_ARRAY || t == T_MAP)
        r->bad = 1;
}

static size_t bytes(rd_t *r, int kind, const uint8_t **b)
{
    uint64_t v = 0;
    if (head(r, &v) != kind) {
        r->bad = 1;
        return 0;
    }
    *b = r->p;
    r->p += v;
    return (size_t)v;
}

static int count(rd_t *r, int kind)
{
    uint64_t v = 0;
    if (head(r, &v) != kind)
        r->bad = 1;
    return r->bad ? 0 : (int)v;
}

static int is(const uint8_t *b, size_t n, const char *s) { return n == strlen(s) && memcmp(b, s, n) == 0; }

static int yes(rd_t *r)
{
    uint64_t v = 0;
    if (head(r, &v) != T_SIMPLE || (v != 20 && v != 21))
        r->bad = 1;
    return v == 21;
}

/* Text for the screen and the safe: no control letters, cut between letters. */
static void text(rd_t *r, char *out, size_t cap)
{
    const uint8_t *b = NULL;
    size_t n = bytes(r, T_TEXT, &b), k = 0;
    for (size_t i = 0; i < n && k + 1 < cap; i++)
        if (b[i] >= 0x20 && b[i] != 0x7f)
            out[k++] = (char)b[i];
    if (n >= cap)
        while (k && ((unsigned char)out[k - 1] & 0xc0) == 0x80)
            k--;
    if (n >= cap && k && (unsigned char)out[k - 1] >= 0xc0)
        k--;
    out[k] = '\0';
}

typedef struct { uint8_t *p; size_t n; } wr_t;

static void put_head(wr_t *w, int kind, uint64_t v)
{
    int n = v < 24 ? 0 : v < 256 ? 1 : v < 65536 ? 2 : 4;
    w->p[w->n++] = (uint8_t)(kind << 5 | (n ? 23 + (n == 1 ? 1 : n == 2 ? 2 : 3) : (int)v));
    while (n)
        w->p[w->n++] = (uint8_t)(v >> (8 * --n));
}
static void put_raw(wr_t *w, const void *b, size_t n) { memcpy(w->p + w->n, b, n); w->n += n; }
static void put_bytes(wr_t *w, const void *b, size_t n) { put_head(w, T_BYTES, n); put_raw(w, b, n); }
static void put_text(wr_t *w, const char *s) { put_head(w, T_TEXT, strlen(s)); put_raw(w, s, strlen(s)); }

/* ---- The ids it gives out ---- */

/* 16 random bytes and a mark only this V1 can make, for this site. So it knows its own
 * without opening the safe, and an id says nothing about the account. */
static void mark(const ctap_env_t *env, const uint8_t *half, const uint8_t site[32], uint8_t out[16])
{
    uint8_t m[32];
    ks_hmac(env->device, 32, half, 16, site, 32, m);
    memcpy(out, m, 16);
}

static int ours(const ctap_env_t *env, const uint8_t *id, size_t n, const uint8_t site[32])
{
    uint8_t m[16], d = 0;
    if (n != KS_PK_ID)
        return 0;
    mark(env, id, site, m);
    for (int i = 0; i < 16; i++)
        d |= m[i] ^ id[16 + i];
    return !d && env->known(id);
}

/* A list of {"id", "type"}; keeps those that are ours. */
#define IDS 32
static int id_list(rd_t *r, const ctap_env_t *env, const uint8_t site[32], uint8_t out[IDS][KS_PK_ID], int *all)
{
    int k = count(r, T_ARRAY), n = 0;
    *all = k;
    while (k-- > 0 && !r->bad) {
        const uint8_t *id = NULL;
        size_t id_n = 0;
        for (int m = count(r, T_MAP); m > 0 && !r->bad; m--) {
            const uint8_t *w = NULL;
            size_t wn = bytes(r, T_TEXT, &w);
            if (!r->bad && is(w, wn, "id"))
                id_n = bytes(r, T_BYTES, &id);
            else
                skip(r, 0);
        }
        if (id && !r->bad && n < IDS && ours(env, id, id_n, site))
            memcpy(out[n++], id, KS_PK_ID);
    }
    return n;
}

static int in_list(const uint8_t id[KS_PK_ID], uint8_t l[IDS][KS_PK_ID], int n)
{
    while (n-- > 0)
        if (memcmp(l[n], id, KS_PK_ID) == 0)
            return 1;
    return 0;
}

/* ---- The commands ---- */

#define UP 0x01
#define UV 0x04
#define AT 0x40

typedef struct {
    const uint8_t *hash;
    char site[64], user[64], shown[64];
    uint8_t uid[64];
    int uid_n, es256, algs, up, pin, pin_n, listed, mine;
    int long_site;
    uint8_t list[IDS][KS_PK_ID];
    const uint8_t *raw_list;
    rd_t at_list;
} req_t;

static int fail(uint8_t *out, int e) { out[0] = (uint8_t)e; return 1; }

static int answer(int a) { return a == PK_YES ? E_OK : a == PK_CANCEL ? E_CANCEL : a == PK_TIMEOUT ? E_TIMEOUT : E_DENIED; }

static size_t info(uint8_t *out)
{
    wr_t w = {out, 0};
    out[w.n++] = E_OK;
    put_head(&w, T_MAP, 4);
    put_head(&w, T_UINT, 1), put_head(&w, T_ARRAY, 1), put_text(&w, "FIDO_2_0");
    put_head(&w, T_UINT, 3), put_bytes(&w, AAGUID, 16);
    put_head(&w, T_UINT, 4), put_head(&w, T_MAP, 3);
    put_text(&w, "rk"), put_head(&w, T_SIMPLE, 21);
    put_text(&w, "up"), put_head(&w, T_SIMPLE, 21);
    put_text(&w, "uv"), put_head(&w, T_SIMPLE, 21);          /* the knock is that */
    put_head(&w, T_UINT, 5), put_head(&w, T_UINT, 1200);
    return w.n;
}

static void site_name(rd_t *r, req_t *q)
{
    const uint8_t *b = NULL;
    rd_t at = *r;
    q->long_site = bytes(&at, T_TEXT, &b) >= sizeof q->site;
    text(r, q->site, sizeof q->site);
}

/* make: authenticatorMakeCredential, else authenticatorGetAssertion */
static int parse(rd_t *r, int make, req_t *q)
{
    memset(q, 0, sizeof *q);
    q->up = 1;
    q->pin_n = -1;
    for (int n = count(r, T_MAP); n > 0 && !r->bad; n--) {
        uint64_t k = 0;
        const uint8_t *b = NULL;
        size_t bn;
        if (head(r, &k) != T_UINT)
            return r->bad = 1, E_CBOR;
        if (make)                      /* the same things under other numbers */
            k = k == 1 ? 'h' : k == 2 ? 's' : k == 3 ? 'u' : k == 4 ? 'a' : k == 5 ? 'l' : k == 7 ? 'o' : k == 8 ? 'p' : 0;
        else
            k = k == 1 ? 't' : k == 2 ? 'h' : k == 3 ? 'l' : k == 5 ? 'o' : k == 6 ? 'p' : 0;
        switch (k) {
        case 'h':
            if (bytes(r, T_BYTES, &q->hash) != 32)
                r->bad = 1;
            break;
        case 't':
            site_name(r, q);
            break;
        case 's':
        case 'u':
            for (int m = count(r, T_MAP); m > 0 && !r->bad; m--) {
                bn = bytes(r, T_TEXT, &b);
                if (r->bad)
                    break;
                if (k == 's' && is(b, bn, "id")) {
                    site_name(r, q);
                } else if (k == 'u' && is(b, bn, "id")) {
                    bn = bytes(r, T_BYTES, &b);
                    if (bn > sizeof q->uid)
                        r->bad = 1;
                    else if (!r->bad)
                        memcpy(q->uid, b, bn), q->uid_n = (int)bn;
                } else if (k == 'u' && is(b, bn, "name")) {
                    text(r, q->user, sizeof q->user);
                } else if (k == 'u' && is(b, bn, "displayName")) {
                    text(r, q->shown, sizeof q->shown);
                } else {
                    skip(r, 0);
                }
            }
            break;
        case 'a':
            for (int m = count(r, T_ARRAY); m > 0 && !r->bad; m--)
                for (int e = count(r, T_MAP); e > 0 && !r->bad; e--) {
                    bn = bytes(r, T_TEXT, &b);
                    if (!r->bad && is(b, bn, "alg")) {
                        uint64_t v = 0;
                        int t = head(r, &v);
                        q->algs++;
                        q->es256 |= t == T_NEG && v == 6;       /* -7 */
                    } else {
                        skip(r, 0);
                    }
                }
            break;
        case 'l':
            q->listed = 1;
            q->at_list = *r;           /* read when the site is known */
            skip(r, 0);
            break;
        case 'o':
            for (int m = count(r, T_MAP); m > 0 && !r->bad; m--) {
                bn = bytes(r, T_TEXT, &b);
                if (!r->bad && is(b, bn, "up"))
                    q->up = yes(r);
                else
                    skip(r, 0);
            }
            break;
        case 'p':
            q->pin_n = (int)bytes(r, T_BYTES, &b);
            break;
        default:
            skip(r, 0);
        }
    }
    if (r->bad)
        return E_CBOR;
    if (!q->hash || !q->site[0] || (make && (!q->algs || !q->uid_n)))
        return E_MISSING;
    return q->long_site ? E_OPTION : E_OK;       /* never a cut name before a person's eyes */
}

/* The signed part: the site's hash, what the person did, a count that stays 0. */
static size_t auth_data(uint8_t *out, const uint8_t site[32], int flags)
{
    memcpy(out, site, 32);
    out[32] = (uint8_t)flags;
    memset(out + 33, 0, 4);
    return 37;
}

static size_t sign(const uint8_t key[32], const uint8_t *ad, size_t n, const uint8_t hash[32], uint8_t der[72])
{
    v1_sha256_ctx_t c;
    uint8_t h[32], r[32], s[32];
    v1_sha256_init(&c);
    v1_sha256_update(&c, ad, n);
    v1_sha256_update(&c, hash, 32);
    v1_sha256_final(&c, h);
    p256_sign(key, h, r, s);
    return p256_der(r, s, der);
}

static size_t create(const ctap_env_t *env, rd_t *r, uint8_t *out)
{
    static req_t q;
    static ks_pk_t old[KS_PK_MAX], pk;
    uint8_t site[32], x[32], y[32], der[72], ad[256];
    int e = parse(r, 1, &q), all = 0, n = 0;
    if (e)
        return (size_t)fail(out, e);
    if (!q.es256)
        return (size_t)fail(out, E_ALG);
    v1_sha256((const uint8_t *)q.site, strlen(q.site), site);
    if (q.listed)
        n = id_list(&q.at_list, env, site, q.list, &all);
    if (q.pin_n >= 0) {                /* "which of these keys do you mean?" */
        e = answer(env->ask(PK_TOUCH, "", ""));
        return (size_t)fail(out, e ? e : q.pin_n ? E_PIN_AUTH : E_PIN_NOT_SET);
    }
    int dummy = strcmp(q.site, ".dummy") == 0;
    e = answer(env->ask(dummy ? PK_TOUCH : PK_CREATE, q.site, q.user[0] ? q.user : q.shown));
    if (e)
        return (size_t)fail(out, e);
    if (!dummy) {
        int have = env->find(q.site, old, KS_PK_MAX), hit = 0;
        for (int i = 0; i < have; i++)
            hit |= in_list(old[i].id, q.list, n);
        ks_wipe(old, sizeof old);
        if (hit)
            return (size_t)fail(out, E_EXCLUDED);
    }
    memset(&pk, 0, sizeof pk);
    memcpy(pk.site, q.site, sizeof pk.site);
    memcpy(pk.user, q.user, sizeof pk.user);
    memcpy(pk.shown, q.shown, sizeof pk.shown);
    memcpy(pk.uid, q.uid, sizeof pk.uid);
    pk.uid_n = q.uid_n;
    env->random(pk.id, 16);
    mark(env, pk.id, site, pk.id + 16);
    do
        env->random(pk.key, 32);
    while (p256_public(pk.key, x, y) != 0);
    if (!dummy && env->save(&pk) != 0) {
        ks_wipe(&pk, sizeof pk);
        return (size_t)fail(out, E_FULL);
    }
    wr_t a = {ad, auth_data(ad, site, UP | UV | AT)};
    put_raw(&a, AAGUID, 16);
    put_raw(&a, "\0\x20", 2);          /* the id's length */
    put_raw(&a, pk.id, KS_PK_ID);
    put_head(&a, T_MAP, 5);            /* the public key as COSE: EC2, ES256, P-256 */
    put_raw(&a, "\x01\x02\x03\x26\x20\x01\x21", 7), put_bytes(&a, x, 32);
    put_raw(&a, "\x22", 1), put_bytes(&a, y, 32);
    size_t dn = sign(pk.key, ad, a.n, q.hash, der);
    ks_wipe(&pk, sizeof pk);
    wr_t w = {out, 0};
    out[w.n++] = E_OK;
    put_head(&w, T_MAP, 3);
    put_head(&w, T_UINT, 1), put_text(&w, "packed");
    put_head(&w, T_UINT, 2), put_bytes(&w, ad, a.n);
    put_head(&w, T_UINT, 3), put_head(&w, T_MAP, 2);
    put_text(&w, "alg"), put_head(&w, T_NEG, 6);
    put_text(&w, "sig"), put_bytes(&w, der, dn);
    return w.n;
}

static size_t login(const ctap_env_t *env, rd_t *r, uint8_t *out)
{
    static req_t q;
    static ks_pk_t have[KS_PK_MAX];
    uint8_t site[32], ad[64], der[72];
    int e = parse(r, 0, &q), all = 0, n = 0, k = 0;
    if (e)
        return (size_t)fail(out, e);
    v1_sha256((const uint8_t *)q.site, strlen(q.site), site);
    if (q.listed)
        n = id_list(&q.at_list, env, site, q.list, &all);
    if (q.pin_n >= 0) {
        e = answer(env->ask(PK_TOUCH, "", ""));
        return (size_t)fail(out, e ? e : q.pin_n ? E_PIN_AUTH : E_PIN_NOT_SET);
    }
    if ((all && !n) || (!q.up && !n))
        return (size_t)fail(out, E_NONE);
    ks_pk_t *use = &have[0];
    if (!q.up) {
        /* "Do you know this one?", nobody asked. It does; the signature is one no site
         * takes: a key made for it and thrown away, and "nobody was there" in it. */
        uint8_t x[32], y[32];
        memset(use, 0, sizeof *use);
        memcpy(use->id, q.list[0], KS_PK_ID);
        do
            env->random(use->key, 32);
        while (p256_public(use->key, x, y) != 0);
    } else {
        e = answer(env->ask(PK_LOGIN, q.site, ""));
        if (e)
            return (size_t)fail(out, e);
        int f = env->find(q.site, have, KS_PK_MAX);
        for (int i = 0; i < f; i++)
            if (!all || in_list(have[i].id, q.list, n)) {
                if (k != i)
                    have[k] = have[i];
                k++;
            }
        int which = k > 1 ? env->pick(have, k) : 0;
        if (!k || which < 0) {
            ks_wipe(have, sizeof have);
            return (size_t)fail(out, k ? E_DENIED : E_NONE);
        }
        use = &have[which];
    }
    size_t an = auth_data(ad, site, q.up ? UP | UV : 0), dn = sign(use->key, ad, an, q.hash, der);
    wr_t w = {out, 0};
    int who = use->uid_n > 0;
    out[w.n++] = E_OK;
    put_head(&w, T_MAP, who ? 4 : 3);
    put_head(&w, T_UINT, 1), put_head(&w, T_MAP, 2);
    put_text(&w, "id"), put_bytes(&w, use->id, KS_PK_ID);
    put_text(&w, "type"), put_text(&w, "public-key");
    put_head(&w, T_UINT, 2), put_bytes(&w, ad, an);
    put_head(&w, T_UINT, 3), put_bytes(&w, der, dn);
    if (who) {
        put_head(&w, T_UINT, 4), put_head(&w, T_MAP, 1u + !!use->user[0] + !!use->shown[0]);
        put_text(&w, "id"), put_bytes(&w, use->uid, (size_t)use->uid_n);
        if (use->user[0])
            put_text(&w, "name"), put_text(&w, use->user);
        if (use->shown[0])
            put_text(&w, "displayName"), put_text(&w, use->shown);
    }
    ks_wipe(have, sizeof have);
    return w.n;
}

size_t ctap_command(const ctap_env_t *env, const uint8_t *in, size_t n, uint8_t out[CTAP_MSG])
{
    if (!n)
        return (size_t)fail(out, E_CMD);
    rd_t r = {in + 1, in + n, 0};
    switch (in[0]) {
    case 0x01: return create(env, &r, out);
    case 0x02: return login(env, &r, out);
    case 0x04: return info(out);
    case 0x07: return (size_t)fail(out, E_NOT_ALLOWED);      /* reset: only by hand, on the V1 */
    case 0x0b: return (size_t)fail(out, answer(env->ask(PK_TOUCH, "", "")));
    default:   return (size_t)fail(out, E_CMD);
    }
}

/* ---- CTAPHID ---- */

#define ALL 0xffffffffu
enum { C_PING = 0x81, C_MSG = 0x83, C_INIT = 0x86, C_CBOR = 0x90, C_CANCEL = 0x91, C_ALIVE = 0xbb, C_ERROR = 0xbf };
enum { H_CMD = 1, H_LEN = 3, H_SEQ = 4, H_TIMEOUT = 5, H_BUSY = 6, H_CID = 0x0b };
#define PART_MS 600                    /* from one part of a message to the next */

static uint32_t cid_of(const uint8_t *r) { return (uint32_t)r[0] << 24 | (uint32_t)r[1] << 16 | (uint32_t)r[2] << 8 | r[3]; }

static void say(chid_t *c, uint32_t cid, int cmd, const uint8_t *b, size_t n)
{
    uint8_t r[64] = {(uint8_t)(cid >> 24), (uint8_t)(cid >> 16), (uint8_t)(cid >> 8), (uint8_t)cid,
                     (uint8_t)cmd, (uint8_t)(n >> 8), (uint8_t)n};
    size_t k = n < 57 ? n : 57;
    memcpy(r + 7, b, k);
    c->send(c->ctx, r);
    for (uint8_t seq = 0; k < n; seq++) {
        size_t m = n - k < 59 ? n - k : 59;
        memset(r + 4, 0, 60);
        r[4] = seq;
        memcpy(r + 5, b + k, m);
        c->send(c->ctx, r);
        k += m;
    }
}

static void error(chid_t *c, uint32_t cid, uint8_t e) { say(c, cid, C_ERROR, &e, 1); }

void chid_init(chid_t *c)
{
    c->next = 1;
    c->cid = c->busy = 0;
}

static void whole(chid_t *c)
{
    uint32_t cid = c->cid;
    c->cid = 0;
    if (c->cmd == C_PING) {
        say(c, cid, C_PING, c->msg, c->want);
    } else if (c->cmd == C_CBOR) {
        c->busy = cid;
        c->alive = c->at;
        c->run(c->ctx, c->msg, c->want);
    } else {
        error(c, cid, H_CMD);          /* no U2F: that is from before passkeys */
    }
}

void chid_report(chid_t *c, const uint8_t r[64], long now)
{
    uint32_t cid = cid_of(r);
    if (!(r[4] & 0x80)) {              /* a later part */
        if (cid != c->cid || !c->cid)
            return;
        if (r[4] != c->seq++) {
            c->cid = 0;
            error(c, cid, H_SEQ);
            return;
        }
        size_t m = c->want - c->got < 59 ? c->want - c->got : 59;
        memcpy(c->msg + c->got, r + 5, m);
        c->got += m;
        c->at = now;
        if (c->got == c->want)
            whole(c);
        return;
    }
    size_t n = (size_t)r[5] << 8 | r[6];
    if (r[4] == C_INIT) {
        uint8_t a[17];
        if (n != 8 || !cid) {
            error(c, cid, cid ? H_LEN : H_CID);
            return;
        }
        if (cid == c->cid)
            c->cid = 0;                /* begun anew */
        if (cid == c->busy && cid != ALL)
            c->cancel(c->ctx);
        uint32_t give = cid == ALL ? c->next++ : cid;
        memcpy(a, r + 7, 8);
        a[8] = (uint8_t)(give >> 24), a[9] = (uint8_t)(give >> 16), a[10] = (uint8_t)(give >> 8), a[11] = (uint8_t)give;
        a[12] = 2, a[13] = 1, a[14] = 0, a[15] = 0;
        a[16] = 0x04 | 0x08;           /* CBOR yes, U2F no */
        say(c, cid, C_INIT, a, sizeof a);
        return;
    }
    if (!cid || cid == ALL || cid >= c->next) {
        error(c, cid, H_CID);
        return;
    }
    if (r[4] == C_CANCEL) {
        if (cid == c->busy)
            c->cancel(c->ctx);
        return;
    }
    if (c->busy || (c->cid && c->cid != cid)) {
        error(c, cid, H_BUSY);
        return;
    }
    if (n > sizeof c->msg) {
        error(c, cid, H_LEN);
        return;
    }
    c->cid = cid;
    c->cmd = r[4];
    c->seq = 0;
    c->want = n;
    c->got = n < 57 ? n : 57;
    c->at = now;
    memcpy(c->msg, r + 7, c->got);
    if (c->got == c->want)
        whole(c);
}

void chid_tick(chid_t *c, long now, int asking)
{
    if (c->cid && now - c->at > PART_MS) {
        uint32_t cid = c->cid;
        c->cid = 0;
        error(c, cid, H_TIMEOUT);
    }
    if (c->busy && now - c->alive >= 100) {
        uint8_t s = asking ? 2 : 1;
        c->alive = now;
        say(c, c->busy, C_ALIVE, &s, 1);
    }
}

void chid_done(chid_t *c, const uint8_t *msg, size_t n)
{
    uint32_t cid = c->busy;
    c->busy = 0;
    if (cid)
        say(c, cid, C_CBOR, msg, n);
}
