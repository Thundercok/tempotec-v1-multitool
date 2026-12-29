#include "p256.h"

#include <string.h>

#include "keysafe.h"

typedef uint32_t fe[8];                /* least significant word first */
typedef struct { const uint32_t m[8], rr[8]; uint32_t inv; } mod_t;      /* rr = 2^512 mod m, inv = -1/m mod 2^32 */

static const mod_t P = {
    {0xffffffff, 0xffffffff, 0xffffffff, 0, 0, 0, 1, 0xffffffff},
    {3, 0, 0xffffffff, 0xfffffffb, 0xfffffffe, 0xffffffff, 0xfffffffd, 4}, 1};
static const mod_t N = {
    {0xfc632551, 0xf3b9cac2, 0xa7179e84, 0xbce6faad, 0xffffffff, 0xffffffff, 0, 0xffffffff},
    {0xbe79eea2, 0x83244c95, 0x49bd6fa6, 0x4699799c, 0x2b6bec59, 0x2845b239, 0xf3d95620, 0x66e12d94}, 0xee00bc4f};
static const fe B = {0x27d2604b, 0x3bce3c3e, 0xcc53b0f6, 0x651d06b0, 0x769886bc, 0xb3ebbd55, 0xaa3a93e7, 0x5ac635d8};
static const fe GX = {0xd898c296, 0xf4a13945, 0x2deb33a0, 0x77037d81, 0x63a440f2, 0xf8bce6e5, 0xe12c4247, 0x6b17d1f2};
static const fe GY = {0x37bf51f5, 0xcbb64068, 0x6b315ece, 0x2bce3357, 0x7c0f9e16, 0x8ee7eb4a, 0xfe1a7f9b, 0x4fe342e2};
static const fe ONE = {1};

/* r = a - m when a (with the carry above it) is not below m, else a. */
static void reduce(fe r, const fe a, uint32_t top, const mod_t *m)
{
    fe t;
    uint64_t b = 0;
    for (int i = 0; i < 8; i++) {
        b = (uint64_t)a[i] - m->m[i] - b;
        t[i] = (uint32_t)b;
        b = b >> 63;
    }
    uint32_t keep = 0u - (uint32_t)(((uint64_t)top - b) >> 63);      /* all ones: a was below m */
    for (int i = 0; i < 8; i++)
        r[i] = (a[i] & keep) | (t[i] & ~keep);
}

static void add(fe r, const fe a, const fe b, const mod_t *m)
{
    uint64_t c = 0;
    fe t;
    for (int i = 0; i < 8; i++) {
        c += (uint64_t)a[i] + b[i];
        t[i] = (uint32_t)c;
        c >>= 32;
    }
    reduce(r, t, (uint32_t)c, m);
}

static void sub(fe r, const fe a, const fe b, const mod_t *m)
{
    uint64_t w = 0, c = 0;
    fe t;
    for (int i = 0; i < 8; i++) {
        w = (uint64_t)a[i] - b[i] - w;
        t[i] = (uint32_t)w;
        w = w >> 63;
    }
    uint32_t mask = 0u - (uint32_t)w;
    for (int i = 0; i < 8; i++) {
        c += (uint64_t)t[i] + (m->m[i] & mask);
        r[i] = (uint32_t)c;
        c >>= 32;
    }
}

/* Montgomery: a b / 2^256 */
static void mul(fe r, const fe a, const fe b, const mod_t *m)
{
    uint32_t t[10] = {0};
    for (int i = 0; i < 8; i++) {
        uint64_t c = 0;
        for (int j = 0; j < 8; j++) {
            c += (uint64_t)a[j] * b[i] + t[j];
            t[j] = (uint32_t)c;
            c >>= 32;
        }
        c += t[8];
        t[8] = (uint32_t)c;
        t[9] = (uint32_t)(c >> 32);
        uint32_t q = t[0] * m->inv;
        c = ((uint64_t)q * m->m[0] + t[0]) >> 32;
        for (int j = 1; j < 8; j++) {
            c += (uint64_t)q * m->m[j] + t[j];
            t[j - 1] = (uint32_t)c;
            c >>= 32;
        }
        c += t[8];
        t[7] = (uint32_t)c;
        t[8] = t[9] + (uint32_t)(c >> 32);
    }
    reduce(r, t, t[8], m);
}

static void in(fe r, const fe a, const mod_t *m) { mul(r, a, m->rr, m); }
static void out(fe r, const fe a, const mod_t *m) { mul(r, a, ONE, m); }

/* 1/a, as a^(m-2). The exponent is no secret. */
static void inverse(fe r, const fe a, const mod_t *m)
{
    fe e, x;
    static const fe two = {2};
    uint64_t w = 0;
    for (int i = 0; i < 8; i++) {
        w = (uint64_t)m->m[i] - two[i] - w;
        e[i] = (uint32_t)w;
        w = w >> 63;
    }
    in(x, ONE, m);
    for (int i = 255; i >= 0; i--) {
        mul(x, x, x, m);
        if (e[i / 32] >> (i % 32) & 1)
            mul(x, x, a, m);
    }
    memcpy(r, x, sizeof(fe));
}

typedef struct { fe x, y, z; } pt;

/* p + q, any two points, also the same one or none (their algorithm 4, a = -3). */
static void point_add(pt *r, const pt *p, const pt *q, const fe b)
{
    fe t0, t1, t2, t3, t4, x3, y3, z3;
#define M(a, c, d) mul(a, c, d, &P)
#define A(a, c, d) add(a, c, d, &P)
#define S(a, c, d) sub(a, c, d, &P)
    M(t0, p->x, q->x); M(t1, p->y, q->y); M(t2, p->z, q->z);
    A(t3, p->x, p->y); A(t4, q->x, q->y); M(t3, t3, t4);
    A(t4, t0, t1); S(t3, t3, t4); A(t4, p->y, p->z);
    A(x3, q->y, q->z); M(t4, t4, x3); A(x3, t1, t2);
    S(t4, t4, x3); A(x3, p->x, p->z); A(y3, q->x, q->z);
    M(x3, x3, y3); A(y3, t0, t2); S(y3, x3, y3);
    M(z3, b, t2); S(x3, y3, z3); A(z3, x3, x3);
    A(x3, x3, z3); S(z3, t1, x3); A(x3, t1, x3);
    M(y3, b, y3); A(t1, t2, t2); A(t2, t1, t2);
    S(y3, y3, t2); S(y3, y3, t0); A(t1, y3, y3);
    A(y3, t1, y3); A(t1, t0, t0); A(t0, t1, t0);
    S(t0, t0, t2); M(t1, t4, y3); M(t2, t0, y3);
    M(y3, x3, z3); A(y3, y3, t2); M(x3, t3, x3);
    S(x3, x3, t1); M(z3, t4, z3); M(t1, t3, t0);
    A(z3, z3, t1);
#undef M
#undef A
#undef S
    memcpy(r->x, x3, sizeof(fe));
    memcpy(r->y, y3, sizeof(fe));
    memcpy(r->z, z3, sizeof(fe));
}

/* k times p: always doubled, always added, one of the two kept. */
static void point_mul(pt *r, const fe k, const pt *p)
{
    fe b;
    pt a, t;
    in(b, B, &P);
    memset(&a, 0, sizeof a);
    in(a.y, ONE, &P);                  /* none: 0, 1, 0 */
    for (int i = 255; i >= 0; i--) {
        point_add(&a, &a, &a, b);
        point_add(&t, &a, p, b);
        uint32_t mask = 0u - (k[i / 32] >> (i % 32) & 1), *d = a.x, *s = t.x;
        for (int j = 0; j < 24; j++)
            d[j] = (d[j] & ~mask) | (s[j] & mask);
    }
    *r = a;
    ks_wipe(&a, sizeof a);
    ks_wipe(&t, sizeof t);
}

static void flat(fe x, fe y, const pt *p)
{
    fe z;
    inverse(z, p->z, &P);
    mul(x, p->x, z, &P);
    out(x, x, &P);
    if (y) {
        mul(y, p->y, z, &P);
        out(y, y, &P);
    }
}

static void base(pt *g)
{
    in(g->x, GX, &P);
    in(g->y, GY, &P);
    in(g->z, ONE, &P);
}

static void get(fe r, const uint8_t b[32])
{
    for (int i = 0; i < 8; i++)
        r[i] = (uint32_t)b[31 - 4 * i] | (uint32_t)b[30 - 4 * i] << 8 | (uint32_t)b[29 - 4 * i] << 16 | (uint32_t)b[28 - 4 * i] << 24;
}

static void put(uint8_t b[32], const fe a)
{
    for (int i = 0; i < 32; i++)
        b[31 - i] = (uint8_t)(a[i / 4] >> (8 * (i % 4)));
}

static int zero(const fe a)
{
    uint32_t v = 0;
    for (int i = 0; i < 8; i++)
        v |= a[i];
    return v == 0;
}

/* 1..n-1? */
static int good(const fe a)
{
    uint64_t w = 0;
    for (int i = 0; i < 8; i++)
        w = ((uint64_t)a[i] - N.m[i] - w) >> 63;
    return (int)w & !zero(a);
}

int p256_public(const uint8_t key[32], uint8_t x[32], uint8_t y[32])
{
    fe d, ax, ay;
    pt g, q;
    get(d, key);
    int ok = good(d);
    if (ok) {
        base(&g);
        point_mul(&q, d, &g);
        flat(ax, ay, &q);
        put(x, ax);
        put(y, ay);
    }
    ks_wipe(d, sizeof d);
    return ok ? 0 : -1;
}

/* RFC 6979 with HMAC-SHA256: the next number to try. */
typedef struct { uint8_t k[32], v[32]; } drbg_t;

static void feed(drbg_t *g, uint8_t tag, const uint8_t *d, const uint8_t *h)
{
    uint8_t m[33 + 64];
    size_t n = 33;
    memcpy(m, g->v, 32);
    m[32] = tag;
    if (d) {
        memcpy(m + 33, d, 32);
        memcpy(m + 65, h, 32);
        n = 97;
    }
    ks_hmac(g->k, 32, m, n, NULL, 0, g->k);
    ks_hmac(g->k, 32, g->v, 32, NULL, 0, g->v);
    ks_wipe(m, sizeof m);
}

void p256_sign(const uint8_t key[32], const uint8_t hash[32], uint8_t r[32], uint8_t s[32])
{
    fe d, z, k, x, t, u;
    drbg_t g;
    pt b, q;
    uint8_t hr[32];
    get(d, key);
    get(z, hash);
    reduce(z, z, 0, &N);
    put(hr, z);
    memset(g.k, 0, 32);
    memset(g.v, 1, 32);
    feed(&g, 0, key, hr);
    feed(&g, 1, key, hr);
    base(&b);
    for (;;) {
        ks_hmac(g.k, 32, g.v, 32, NULL, 0, g.v);
        get(k, g.v);
        if (good(k)) {
            point_mul(&q, k, &b);
            flat(x, NULL, &q);
            reduce(x, x, 0, &N);
            if (!zero(x)) {
                in(t, d, &N);          /* s = (z + r d) / k */
                mul(t, t, x, &N);
                add(t, t, z, &N);
                in(u, k, &N);
                inverse(u, u, &N);
                mul(t, t, u, &N);
                if (!zero(t))
                    break;
            }
        }
        feed(&g, 0, NULL, NULL);
    }
    put(r, x);
    put(s, t);
    ks_wipe(d, sizeof d);
    ks_wipe(k, sizeof k);
    ks_wipe(u, sizeof u);
    ks_wipe(&g, sizeof g);
    ks_wipe(&q, sizeof q);
}

int p256_verify(const uint8_t x[32], const uint8_t y[32], const uint8_t hash[32], const uint8_t r[32], const uint8_t s[32])
{
    fe fr, fs, z, w, u1, u2, bm, v;
    pt g, q, a, b;
    get(fr, r);
    get(fs, s);
    get(z, hash);
    reduce(z, z, 0, &N);
    if (!good(fr) || !good(fs))
        return -1;
    in(w, fs, &N);
    inverse(w, w, &N);
    mul(u1, z, w, &N);
    mul(u2, fr, w, &N);
    base(&g);
    get(v, x);
    in(q.x, v, &P);
    get(v, y);
    in(q.y, v, &P);
    in(q.z, ONE, &P);
    point_mul(&a, u1, &g);
    point_mul(&b, u2, &q);
    in(bm, B, &P);
    point_add(&a, &a, &b, bm);
    if (zero(a.z))
        return -1;
    flat(v, NULL, &a);
    reduce(v, v, 0, &N);
    return memcmp(v, fr, sizeof v) == 0 ? 0 : -1;
}

static size_t der_int(const uint8_t a[32], uint8_t *o)
{
    int i = 0;
    while (i < 31 && !a[i])
        i++;
    int pad = a[i] >> 7, n = 32 - i;
    o[0] = 2;
    o[1] = (uint8_t)(n + pad);
    o[2] = 0;
    memcpy(o + 2 + pad, a + i, (size_t)n);
    return (size_t)(2 + pad + n);
}

size_t p256_der(const uint8_t r[32], const uint8_t s[32], uint8_t o[72])
{
    size_t n = der_int(r, o + 2);
    n += der_int(s, o + 2 + n);
    o[0] = 0x30;
    o[1] = (uint8_t)n;
    return n + 2;
}
