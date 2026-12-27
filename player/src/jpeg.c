#include "jpeg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Natural (row by row) index of the k-th coefficient in zigzag order. */
static const uint8_t zz[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

typedef struct {
    int present;
    uint8_t vals[256];
    int mincode[17], maxcode[18], valptr[17];
    uint16_t look[512];      /* 9-bit prefix: length << 8 | value, 0 = longer */
} huff_t;

typedef struct {
    int id, h, v, tq, td, ta;
    int pred;
    int fx, fy;              /* upsampling to full size: 1 or 2 */
    int stride;              /* plane width in pixels */
    uint8_t *plane;          /* one MCU row */
    int bw, bh;              /* progressive: MCU-aligned block grid */
    int nx, ny;              /* progressive: non-interleaved block count */
    int16_t *coef;           /* progressive: bw * bh * 64 zigzag coeffs */
} comp_t;

typedef struct {
    const uint8_t *p, *end;
    uint32_t buf;
    int cnt;
    int marker;              /* a marker was met: only zeros follow */
} bits_t;

typedef struct {
    int w, h, nc, hmax, vmax;
    int rgb;                 /* components are R, G, B, not YCbCr */
    int progressive;         /* SOF2 progressive DCT */
    int prog_scans;          /* number of progressive scans decoded */
    int dri;
    int has_q[4];
    uint16_t q[4][64];       /* zigzag order */
    huff_t dc[4], ac[4];
    comp_t c[3];
} dec_t;

/* ---- Huffman ---- */

static int build_huff(huff_t *t, const uint8_t bits[17], const uint8_t *vals, int nvals)
{
    memset(t, 0, sizeof *t);
    memcpy(t->vals, vals, (size_t)nvals);
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        t->valptr[l] = k;
        t->mincode[l] = code;
        for (int i = 0; i < bits[l]; i++, code++, k++) {
            if (code >= (1 << l))
                return -1;                      /* over-subscribed */
            if (l <= 9) {
                int base = code << (9 - l);
                for (int j = 0; j < (1 << (9 - l)); j++)
                    t->look[base + j] = (uint16_t)(l << 8 | vals[k]);
            }
        }
        t->maxcode[l] = bits[l] ? code - 1 : -1;
        code <<= 1;
    }
    t->maxcode[17] = 0x7FFFFFFF;
    t->present = 1;
    return 0;
}

static void fill(bits_t *b)
{
    while (b->cnt <= 24) {
        unsigned byte = 0;
        if (!b->marker && b->p < b->end) {
            byte = *b->p;
            if (byte == 0xFF) {
                unsigned next = b->p + 1 < b->end ? b->p[1] : 0xD9;
                if (next == 0x00) {
                    b->p += 2;
                } else {
                    b->marker = 1;              /* leave the marker in place */
                    byte = 0;
                }
            } else {
                b->p++;
            }
        }
        b->buf |= (uint32_t)byte << (24 - b->cnt);
        b->cnt += 8;
    }
}

static int getbits(bits_t *b, int n)
{
    if (n == 0)
        return 0;
    fill(b);
    int v = (int)(b->buf >> (32 - n));
    b->buf <<= n;
    b->cnt -= n;
    return v;
}

static int extend(int v, int s)
{
    return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v;
}

static int decode_huff(bits_t *b, const huff_t *t)
{
    fill(b);
    unsigned e = t->look[b->buf >> 23];
    if (e) {
        int l = (int)(e >> 8);
        b->buf <<= l;
        b->cnt -= l;
        return (int)(e & 0xFF);
    }
    for (int l = 10; l <= 16; l++) {
        int code = (int)(b->buf >> (32 - l));
        if (code <= t->maxcode[l]) {
            b->buf <<= l;
            b->cnt -= l;
            return t->vals[t->valptr[l] + code - t->mincode[l]];
        }
    }
    return -1;
}

/* ---- inverse DCT: the "islow" integer method (CONST_BITS 13) ---- */

#define CB 13
#define P1 2
#define F0298 2446
#define F0390 3196
#define F0541 4433
#define F0765 6270
#define F0899 7373
#define F1175 9633
#define F1501 12299
#define F1847 15137
#define F1961 16069
#define F2053 16819
#define F2562 20995
#define F3072 25172
#define DESCALE(x, n) (((x) + (1 << ((n)-1))) >> (n))

static uint8_t clamp8(int v)
{
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* The IDCT's int sums stay below 2^31 while every input of a pass is within
 * +-IDCT_LIM (checked at the extremes of each pass). An 8-bit JPEG's
 * dequantized coefficients stay near +-1100, so only broken files reach it. */
#define IDCT_LIM 32767

static int clamp_idct(long long v)
{
    return (int)(v < -IDCT_LIM ? -IDCT_LIM : v > IDCT_LIM ? IDCT_LIM : v);
}

static int dequant(int v, unsigned q)
{
    return clamp_idct((long long)v * q);
}

static void idct(const int *in, uint8_t *out, int stride)
{
    int ws[64];
    for (int c = 0; c < 8; c++) {
        const int *s = in + c;
        int *w = ws + c;
        if (!s[8] && !s[16] && !s[24] && !s[32] && !s[40] && !s[48] && !s[56]) {
            int dc = clamp_idct(s[0] * (1 << P1));
            for (int i = 0; i < 8; i++)
                w[i * 8] = dc;
            continue;
        }
        int z2 = s[16], z3 = s[48];
        int z1 = (z2 + z3) * F0541;
        int t2 = z1 - z3 * F1847, t3 = z1 + z2 * F0765;
        z2 = s[0];
        z3 = s[32];
        int t0 = (z2 + z3) * (1 << CB), t1 = (z2 - z3) * (1 << CB);
        int t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
        t0 = s[56];
        t1 = s[40];
        t2 = s[24];
        t3 = s[8];
        z1 = t0 + t3;
        z2 = t1 + t2;
        z3 = t0 + t2;
        int z4 = t1 + t3, z5 = (z3 + z4) * F1175;
        t0 *= F0298;
        t1 *= F2053;
        t2 *= F3072;
        t3 *= F1501;
        z1 *= -F0899;
        z2 *= -F2562;
        z3 *= -F1961;
        z4 *= -F0390;
        z3 += z5;
        z4 += z5;
        t0 += z1 + z3;
        t1 += z2 + z4;
        t2 += z2 + z3;
        t3 += z1 + z4;
        w[0] = clamp_idct(DESCALE(t10 + t3, CB - P1));
        w[56] = clamp_idct(DESCALE(t10 - t3, CB - P1));
        w[8] = clamp_idct(DESCALE(t11 + t2, CB - P1));
        w[48] = clamp_idct(DESCALE(t11 - t2, CB - P1));
        w[16] = clamp_idct(DESCALE(t12 + t1, CB - P1));
        w[40] = clamp_idct(DESCALE(t12 - t1, CB - P1));
        w[24] = clamp_idct(DESCALE(t13 + t0, CB - P1));
        w[32] = clamp_idct(DESCALE(t13 - t0, CB - P1));
    }
    for (int r = 0; r < 8; r++) {
        const int *w = ws + r * 8;
        uint8_t *o = out + r * stride;
        int z2 = w[2], z3 = w[6];
        int z1 = (z2 + z3) * F0541;
        int t2 = z1 - z3 * F1847, t3 = z1 + z2 * F0765;
        int t0 = (w[0] + w[4]) * (1 << CB), t1 = (w[0] - w[4]) * (1 << CB);
        int t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
        t0 = w[7];
        t1 = w[5];
        t2 = w[3];
        t3 = w[1];
        z1 = t0 + t3;
        z2 = t1 + t2;
        z3 = t0 + t2;
        int z4 = t1 + t3, z5 = (z3 + z4) * F1175;
        t0 *= F0298;
        t1 *= F2053;
        t2 *= F3072;
        t3 *= F1501;
        z1 *= -F0899;
        z2 *= -F2562;
        z3 *= -F1961;
        z4 *= -F0390;
        z3 += z5;
        z4 += z5;
        t0 += z1 + z3;
        t1 += z2 + z4;
        t2 += z2 + z3;
        t3 += z1 + z4;
        const int n = CB + P1 + 3;
        o[0] = clamp8(DESCALE(t10 + t3, n) + 128);
        o[7] = clamp8(DESCALE(t10 - t3, n) + 128);
        o[1] = clamp8(DESCALE(t11 + t2, n) + 128);
        o[6] = clamp8(DESCALE(t11 - t2, n) + 128);
        o[2] = clamp8(DESCALE(t12 + t1, n) + 128);
        o[5] = clamp8(DESCALE(t12 - t1, n) + 128);
        o[3] = clamp8(DESCALE(t13 + t0, n) + 128);
        o[4] = clamp8(DESCALE(t13 - t0, n) + 128);
    }
}

/* ---- one block ---- */

static int decode_block(bits_t *b, dec_t *d, comp_t *c, uint8_t *out, int stride)
{
    int coef[64];
    memset(coef, 0, sizeof coef);
    const uint16_t *q = d->q[c->tq];
    int t = decode_huff(b, &d->dc[c->td]);
    if (t < 0 || t > 11)
        return -1;
    c->pred = clamp_idct((long long)c->pred + (t ? extend(getbits(b, t), t) : 0));
    coef[0] = dequant(c->pred, q[0]);
    for (int k = 1; k < 64;) {
        int rs = decode_huff(b, &d->ac[c->ta]);
        if (rs < 0)
            return -1;
        int r = rs >> 4, s = rs & 15;
        if (s) {
            k += r;
            if (k > 63 || s > 10)
                return -1;
            coef[zz[k]] = dequant(extend(getbits(b, s), s), q[k]);
            k++;
        } else if (r == 15) {
            k += 16;
        } else {
            break;
        }
    }
    idct(coef, out, stride);
    return 0;
}

/* ---- segments ---- */

static int u16(const uint8_t *p)
{
    return p[0] << 8 | p[1];
}

static int read_dqt(dec_t *d, const uint8_t *p, int n)
{
    while (n > 0) {
        int pq = p[0] >> 4, tq = p[0] & 15;
        int need = 1 + 64 * (pq ? 2 : 1);
        if (tq > 3 || pq > 1 || n < need)
            return JPEG_EBADDATA;
        for (int k = 0; k < 64; k++)
            d->q[tq][k] = (uint16_t)(pq ? u16(p + 1 + 2 * k) : p[1 + k]);
        d->has_q[tq] = 1;
        p += need;
        n -= need;
    }
    return 0;
}

static int read_dht(dec_t *d, const uint8_t *p, int n)
{
    while (n > 0) {
        if (n < 17)
            return JPEG_EBADDATA;
        int tc = p[0] >> 4, th = p[0] & 15;
        if (tc > 1 || th > 3)
            return JPEG_EBADDATA;
        uint8_t bits[17] = {0};
        int total = 0;
        for (int l = 1; l <= 16; l++)
            total += bits[l] = p[l];
        if (total > 256 || n < 17 + total)
            return JPEG_EBADDATA;
        if (build_huff(tc ? &d->ac[th] : &d->dc[th], bits, p + 17, total) != 0)
            return JPEG_EBADDATA;
        p += 17 + total;
        n -= 17 + total;
    }
    return 0;
}

static int read_sof(dec_t *d, const uint8_t *p, int n)
{
    if (n < 6 || p[0] != 8)
        return n < 6 ? JPEG_EBADDATA : JPEG_EUNSUPPORTED;      /* 8-bit only */
    d->h = u16(p + 1);
    d->w = u16(p + 3);
    d->nc = p[5];
    if (d->w <= 0 || d->h <= 0)
        return JPEG_EUNSUPPORTED;                              /* DNL height */
    if (d->w > JPEG_MAX_SIDE || d->h > JPEG_MAX_SIDE)
        return JPEG_EUNSUPPORTED;
    if (d->nc != 1 && d->nc != 3)
        return JPEG_EUNSUPPORTED;                              /* CMYK */
    if (n < 6 + 3 * d->nc)
        return JPEG_EBADDATA;
    d->hmax = d->vmax = 1;
    for (int i = 0; i < d->nc; i++) {
        comp_t *c = &d->c[i];
        c->id = p[6 + 3 * i];
        c->h = p[7 + 3 * i] >> 4;
        c->v = p[7 + 3 * i] & 15;
        c->tq = p[8 + 3 * i];
        if (c->h < 1 || c->h > 2 || c->v < 1 || c->v > 2 || c->tq > 3)
            return JPEG_EUNSUPPORTED;
        if (d->nc == 1)
            c->h = c->v = 1;          /* a lone component is never interleaved */
        if (c->h > d->hmax)
            d->hmax = c->h;
        if (c->v > d->vmax)
            d->vmax = c->v;
    }
    for (int i = 0; i < d->nc; i++) {
        comp_t *c = &d->c[i];
        c->fx = d->hmax / c->h;
        c->fy = d->vmax / c->v;
    }
    if (d->nc == 3 && d->c[0].id == 'R' && d->c[1].id == 'G' && d->c[2].id == 'B')
        d->rgb = 1;
    return 0;
}

/* ---- the scan ---- */

static void ycc_to_rgb(int y, int cb, int cr, unsigned *r, unsigned *g, unsigned *b)
{
    cb -= 128;
    cr -= 128;
    int yy = y << 16;
    *r = clamp8((yy + 91881 * cr + 32768) >> 16);
    *g = clamp8((yy - 22554 * cb - 46802 * cr + 32768) >> 16);
    *b = clamp8((yy + 116130 * cb + 32768) >> 16);
}

static void emit_mcu_row(const dec_t *d, int my, int mcuh, int s, int ow, int oh, int orows,
                         uint32_t *acc, cover_img_t *out)
{
    memset(acc, 0, (size_t)ow * orows * 4 * sizeof *acc);
    for (int y = 0; y < mcuh; y++) {
        int iy = my * mcuh + y;
        if (iy >= d->h)
            break;
        uint32_t *arow = acc + (size_t)(y / s) * ow * 4;
        const uint8_t *r0 = d->c[0].plane + (size_t)(y / d->c[0].fy) * d->c[0].stride;
        const uint8_t *r1 = d->nc == 3 ? d->c[1].plane + (size_t)(y / d->c[1].fy) * d->c[1].stride : NULL;
        const uint8_t *r2 = d->nc == 3 ? d->c[2].plane + (size_t)(y / d->c[2].fy) * d->c[2].stride : NULL;
        for (int x = 0; x < d->w; x++) {
            unsigned R, G, B;
            int v0 = r0[x / d->c[0].fx];
            if (!r1) {
                R = G = B = (unsigned)v0;
            } else if (d->rgb) {
                R = (unsigned)v0;
                G = r1[x / d->c[1].fx];
                B = r2[x / d->c[2].fx];
            } else {
                ycc_to_rgb(v0, r1[x / d->c[1].fx], r2[x / d->c[2].fx], &R, &G, &B);
            }
            uint32_t *a = arow + (size_t)(x / s) * 4;
            a[0] += R;
            a[1] += G;
            a[2] += B;
            a[3]++;
        }
    }
    for (int r = 0; r < orows; r++) {
        int oy = (my * mcuh) / s + r;
        if (oy >= oh)
            break;
        const uint32_t *a = acc + (size_t)r * ow * 4;
        uint32_t *o = out->px + (size_t)oy * ow;
        for (int x = 0; x < ow; x++, a += 4) {
            uint32_t n = a[3] ? a[3] : 1;
            o[x] = ((a[0] + n / 2) / n) << 16 | ((a[1] + n / 2) / n) << 8 | ((a[2] + n / 2) / n);
        }
    }
}

static int decode_scan(dec_t *d, const uint8_t *p, const uint8_t *end, int min_w, int min_h,
                       cover_img_t *out)
{
    int mcuw = 8 * d->hmax, mcuh = 8 * d->vmax;
    int mcux = (d->w + mcuw - 1) / mcuw, mcuy = (d->h + mcuh - 1) / mcuh;

    int s = 1;
    if (min_w > 0 || min_h > 0)
        while (s < 8 && (d->w + 2 * s - 1) / (2 * s) >= min_w && (d->h + 2 * s - 1) / (2 * s) >= min_h)
            s *= 2;
    int ow = (d->w + s - 1) / s, oh = (d->h + s - 1) / s;
    int orows = mcuh / s;             /* output rows per MCU row */
    if ((long)ow * oh > JPEG_MAX_OUT)
        return JPEG_EUNSUPPORTED;     /* the V1 has 64 MB; ask for a shrink */

    int ret = JPEG_ENOMEM;
    uint32_t *acc = calloc((size_t)ow * orows * 4, sizeof *acc);
    out->px = malloc((size_t)ow * oh * sizeof *out->px);
    for (int i = 0; i < d->nc; i++) {
        d->c[i].stride = mcux * d->c[i].h * 8;
        d->c[i].plane = malloc((size_t)d->c[i].stride * d->c[i].v * 8);
        if (!d->c[i].plane)
            goto done;
    }
    if (!acc || !out->px)
        goto done;
    out->w = ow;
    out->h = oh;

    bits_t b = {p, end, 0, 0, 0};
    int left = d->dri;
    ret = JPEG_EBADDATA;
    for (int my = 0; my < mcuy; my++) {
        for (int mx = 0; mx < mcux; mx++) {
            for (int i = 0; i < d->nc; i++) {
                comp_t *c = &d->c[i];
                for (int by = 0; by < c->v; by++)
                    for (int bx = 0; bx < c->h; bx++) {
                        uint8_t *dst = c->plane + (size_t)by * 8 * c->stride + (mx * c->h + bx) * 8;
                        if (decode_block(&b, d, c, dst, c->stride) != 0)
                            goto done;
                    }
            }
            if (d->dri && --left == 0 && !(my == mcuy - 1 && mx == mcux - 1)) {
                /* Restart: drop the bits left, step over RSTn, reset DC. */
                const uint8_t *q = b.p;
                while (q + 1 < end && !(q[0] == 0xFF && q[1] >= 0xD0 && q[1] <= 0xD7))
                    q++;
                b.p = q + 2 <= end ? q + 2 : end;
                b.buf = 0;
                b.cnt = 0;
                b.marker = 0;
                for (int i = 0; i < d->nc; i++)
                    d->c[i].pred = 0;
                left = d->dri;
            }
        }
        emit_mcu_row(d, my, mcuh, s, ow, oh, orows, acc, out);
    }
    ret = JPEG_OK;
done:
    free(acc);
    for (int i = 0; i < d->nc; i++) {
        free(d->c[i].plane);
        d->c[i].plane = NULL;
    }
    if (ret != JPEG_OK)
        cover_free(out);
    return ret;
}

/* ---- progressive scans (SOF2) ---- */

static void prog_free(dec_t *d)
{
    for (int i = 0; i < 3; i++) {
        free(d->c[i].coef);
        d->c[i].coef = NULL;
    }
}

static int prog_alloc(dec_t *d)
{
    int mcuw = 8 * d->hmax, mcuh = 8 * d->vmax;
    int mcux = (d->w + mcuw - 1) / mcuw, mcuy = (d->h + mcuh - 1) / mcuh;
    size_t total_blocks = 0;
    for (int i = 0; i < d->nc; i++) {
        comp_t *c = &d->c[i];
        c->bw = mcux * c->h;
        c->bh = mcuy * c->v;
        int cw = (d->w * c->h + d->hmax - 1) / d->hmax;
        int ch = (d->h * c->v + d->vmax - 1) / d->vmax;
        c->nx = (cw + 7) / 8;
        c->ny = (ch + 7) / 8;
        if (c->nx > c->bw || c->ny > c->bh)
            return JPEG_EBADDATA;
        size_t nb = (size_t)c->bw * (size_t)c->bh;
        if (nb > (size_t)JPEG_MAX_PROG_MEM / (64 * sizeof(int16_t)) - total_blocks)
            return JPEG_EUNSUPPORTED;
        total_blocks += nb;
    }
    for (int i = 0; i < d->nc; i++) {
        comp_t *c = &d->c[i];
        c->coef = calloc((size_t)c->bw * (size_t)c->bh * 64, sizeof *c->coef);
        if (!c->coef) {
            prog_free(d);
            return JPEG_ENOMEM;
        }
    }
    return 0;
}

static void prog_restart(bits_t *b, const uint8_t *end, dec_t *d, int *eobrun)
{
    const uint8_t *q = b->p;
    while (q + 1 < end && !(q[0] == 0xFF && q[1] >= 0xD0 && q[1] <= 0xD7))
        q++;
    b->p = q + 2 <= end ? q + 2 : end;
    b->buf = 0;
    b->cnt = 0;
    b->marker = 0;
    for (int i = 0; i < d->nc; i++)
        d->c[i].pred = 0;
    *eobrun = 0;
}

static int prog_dc_block(bits_t *b, const dec_t *d, comp_t *c, int16_t *blk, int ah, int al)
{
    if (ah == 0) {
        int t = decode_huff(b, &d->dc[c->td]);
        if (t < 0 || t > 11)
            return JPEG_EBADDATA;
        c->pred = clamp_idct((long long)c->pred + (t ? extend(getbits(b, t), t) : 0));
        blk[0] = (int16_t)(c->pred * (1 << al));
    } else {
        if (getbits(b, 1))
            blk[0] = (int16_t)(blk[0] + (1 << al));
    }
    return 0;
}

static int prog_ac_first(bits_t *b, const dec_t *d, comp_t *c, int16_t *blk,
                         int ss, int se, int al, int *eobrun)
{
    if (*eobrun > 0) {
        (*eobrun)--;
        return 0;
    }
    for (int k = ss; k <= se;) {
        int rs = decode_huff(b, &d->ac[c->ta]);
        if (rs < 0)
            return JPEG_EBADDATA;
        int r = rs >> 4, s = rs & 15;
        if (s) {
            k += r;
            if (k > se || s > 11)
                return JPEG_EBADDATA;
            blk[k] = (int16_t)(extend(getbits(b, s), s) * (1 << al));
            k++;
        } else if (r == 15) {
            k += 16;
        } else {
            *eobrun = (1 << r) + getbits(b, r) - 1;
            break;
        }
    }
    return 0;
}

static int prog_ac_refine(bits_t *b, const dec_t *d, comp_t *c, int16_t *blk,
                          int ss, int se, int al, int *eobrun)
{
    int p1 = 1 << al;
    int m1 = -p1;
    int k = ss;
    if (*eobrun == 0) {
        for (; k <= se; k++) {
            int rs = decode_huff(b, &d->ac[c->ta]);
            if (rs < 0)
                return JPEG_EBADDATA;
            int r = rs >> 4, s = rs & 15;
            int new_val = 0;
            if (s) {
                if (s != 1)
                    return JPEG_EBADDATA;
                new_val = getbits(b, 1) ? p1 : m1;
            } else if (r != 15) {
                *eobrun = (1 << r) + getbits(b, r);
                break;
            }
            for (; k <= se; k++) {
                if (blk[k] != 0) {
                    if (getbits(b, 1)) {
                        int mag = blk[k] < 0 ? -blk[k] : blk[k];
                        if ((mag & p1) == 0)
                            blk[k] = (int16_t)(blk[k] + (blk[k] > 0 ? p1 : m1));
                    }
                } else {
                    if (--r < 0)
                        break;
                }
            }
            if (s) {
                if (k > se)
                    return JPEG_EBADDATA;
                blk[k] = (int16_t)new_val;
            }
        }
    }
    if (*eobrun > 0) {
        for (; k <= se; k++) {
            if (blk[k] != 0) {
                if (getbits(b, 1)) {
                    int mag = blk[k] < 0 ? -blk[k] : blk[k];
                    if ((mag & p1) == 0)
                        blk[k] = (int16_t)(blk[k] + (blk[k] > 0 ? p1 : m1));
                }
            }
        }
        (*eobrun)--;
    }
    return 0;
}

static int decode_prog_scan(dec_t *d, int ns, comp_t *sc[3], int ss, int se, int ah, int al,
                            const uint8_t *p, const uint8_t *end, const uint8_t **next_out)
{
    if (ss < 0 || se < ss || se > 63 || ah < 0 || ah > 13 || al < 0 || al > 13)
        return JPEG_EBADDATA;
    if (ah != 0 && ah != al + 1)
        return JPEG_EBADDATA;
    if (ss == 0 && se != 0)
        return JPEG_EBADDATA;
    if (ss > 0 && ns != 1)
        return JPEG_EBADDATA;

    for (int i = 0; i < ns; i++)
        sc[i]->pred = 0;

    bits_t b = {p, end, 0, 0, 0};
    int left = d->dri, eobrun = 0;

    if (ns > 1) {
        int mcuw = 8 * d->hmax, mcuh = 8 * d->vmax;
        int mcux = (d->w + mcuw - 1) / mcuw, mcuy = (d->h + mcuh - 1) / mcuh;
        for (int my = 0; my < mcuy; my++) {
            for (int mx = 0; mx < mcux; mx++) {
                for (int ci = 0; ci < ns; ci++) {
                    comp_t *c = sc[ci];
                    for (int by = 0; by < c->v; by++)
                        for (int bx = 0; bx < c->h; bx++) {
                            int16_t *blk = c->coef + ((size_t)(my * c->v + by) * c->bw + (mx * c->h + bx)) * 64;
                            int r = prog_dc_block(&b, d, c, blk, ah, al);
                            if (r != 0)
                                return r;
                        }
                }
                if (d->dri && --left == 0 && !(my == mcuy - 1 && mx == mcux - 1)) {
                    prog_restart(&b, end, d, &eobrun);
                    left = d->dri;
                }
            }
        }
    } else {
        comp_t *c = sc[0];
        for (int by = 0; by < c->ny; by++) {
            for (int bx = 0; bx < c->nx; bx++) {
                int16_t *blk = c->coef + ((size_t)by * c->bw + bx) * 64;
                int r;
                if (ss == 0)
                    r = prog_dc_block(&b, d, c, blk, ah, al);
                else if (ah == 0)
                    r = prog_ac_first(&b, d, c, blk, ss, se, al, &eobrun);
                else
                    r = prog_ac_refine(&b, d, c, blk, ss, se, al, &eobrun);
                if (r != 0)
                    return r;
                if (d->dri && --left == 0 && !(by == c->ny - 1 && bx == c->nx - 1)) {
                    prog_restart(&b, end, d, &eobrun);
                    left = d->dri;
                }
            }
        }
    }

    const uint8_t *q = b.p;
    while (q + 1 < end) {
        if (q[0] == 0xFF) {
            if (q[1] == 0x00) {
                q += 2;
                continue;
            }
            if (q[1] == 0xFF) {
                q++;
                continue;
            }
            break;
        }
        q++;
    }
    *next_out = q;
    return 0;
}

static int render_progressive(dec_t *d, int min_w, int min_h, cover_img_t *out)
{
    for (int i = 0; i < d->nc; i++)
        if (!d->has_q[d->c[i].tq])
            return JPEG_EBADDATA;

    int mcuw = 8 * d->hmax, mcuh = 8 * d->vmax;
    int mcux = (d->w + mcuw - 1) / mcuw, mcuy = (d->h + mcuh - 1) / mcuh;

    int s = 1;
    if (min_w > 0 || min_h > 0)
        while (s < 8 && (d->w + 2 * s - 1) / (2 * s) >= min_w && (d->h + 2 * s - 1) / (2 * s) >= min_h)
            s *= 2;
    int ow = (d->w + s - 1) / s, oh = (d->h + s - 1) / s;
    int orows = mcuh / s;
    if ((long)ow * oh > JPEG_MAX_OUT)
        return JPEG_EUNSUPPORTED;

    int ret = JPEG_ENOMEM;
    uint32_t *acc = calloc((size_t)ow * orows * 4, sizeof *acc);
    out->px = malloc((size_t)ow * oh * sizeof *out->px);
    for (int i = 0; i < d->nc; i++) {
        d->c[i].stride = mcux * d->c[i].h * 8;
        d->c[i].plane = malloc((size_t)d->c[i].stride * d->c[i].v * 8);
        if (!d->c[i].plane)
            goto done;
    }
    if (!acc || !out->px)
        goto done;
    out->w = ow;
    out->h = oh;

    for (int my = 0; my < mcuy; my++) {
        for (int i = 0; i < d->nc; i++) {
            comp_t *c = &d->c[i];
            const uint16_t *q = d->q[c->tq];
            for (int mx = 0; mx < mcux; mx++) {
                for (int by = 0; by < c->v; by++)
                    for (int bx = 0; bx < c->h; bx++) {
                        const int16_t *src = c->coef + ((size_t)(my * c->v + by) * c->bw + (mx * c->h + bx)) * 64;
                        int coef[64];
                        for (int k = 0; k < 64; k++)
                            coef[zz[k]] = dequant(src[k], q[k]);
                        uint8_t *dst = c->plane + (size_t)by * 8 * c->stride + (mx * c->h + bx) * 8;
                        idct(coef, dst, c->stride);
                    }
            }
        }
        emit_mcu_row(d, my, mcuh, s, ow, oh, orows, acc, out);
    }
    ret = JPEG_OK;
done:
    free(acc);
    for (int i = 0; i < d->nc; i++) {
        free(d->c[i].plane);
        d->c[i].plane = NULL;
    }
    if (ret != JPEG_OK)
        cover_free(out);
    return ret;
}

int jpeg_decode(const uint8_t *data, size_t size, int min_w, int min_h, cover_img_t *out)
{
    out->w = out->h = 0;
    out->px = NULL;
    if (size < 4 || data[0] != 0xFF || data[1] != 0xD8)
        return JPEG_EBADDATA;
    dec_t *d = calloc(1, sizeof *d);
    if (!d)
        return JPEG_ENOMEM;
    int ret = JPEG_EBADDATA, have_sof = 0, adobe = -1, saw_eoi = 0;
    const uint8_t *p = data + 2, *end = data + size;
    while (p + 2 <= end) {
        if (p[0] != 0xFF) {
            p++;                              /* garbage between segments */
            continue;
        }
        int m = p[1];
        if (m == 0xFF) {
            p++;                              /* fill byte */
            continue;
        }
        if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) {
            p += 2;
            continue;
        }
        if (m == 0xD9) {
            saw_eoi = 1;
            break;
        }
        if (p + 4 > end)
            break;
        int len = u16(p + 2);
        const uint8_t *seg = p + 4;
        if (len < 2 || seg + len - 2 > end)
            break;
        int n = len - 2;
        int r = 0;
        if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            if (have_sof) {
                r = JPEG_EBADDATA;
            } else {
                r = read_sof(d, seg, n);
                if (r == 0) {
                    d->progressive = (m == 0xC2);
                    if (d->progressive)
                        r = prog_alloc(d);
                    have_sof = (r == 0);
                }
            }
        } else if ((m >= 0xC3 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            r = JPEG_EUNSUPPORTED;            /* lossless, arithmetic */
        } else if (m == 0xC4) {
            r = read_dht(d, seg, n);
        } else if (m == 0xCC) {
            r = JPEG_EUNSUPPORTED;            /* arithmetic conditioning */
        } else if (m == 0xDB) {
            r = read_dqt(d, seg, n);
        } else if (m == 0xDD) {
            if (n < 2)
                r = JPEG_EBADDATA;
            else
                d->dri = u16(seg);
        } else if (m == 0xEE && n >= 12 && memcmp(seg, "Adobe", 5) == 0) {
            adobe = seg[11];
        } else if (m == 0xDA) {
            if (!have_sof || n < 1)
                break;
            int ns = seg[0];
            if (d->progressive) {
                if (ns < 1 || ns > d->nc || n < 1 + 2 * ns + 3) {
                    r = JPEG_EBADDATA;
                } else {
                    int ss = seg[1 + 2 * ns];
                    int se = seg[2 + 2 * ns];
                    int ah = seg[3 + 2 * ns] >> 4;
                    int al = seg[3 + 2 * ns] & 15;
                    comp_t *sc[3] = {NULL, NULL, NULL};
                    for (int i = 0; i < ns && r == 0; i++) {
                        int id = seg[1 + 2 * i], t = seg[2 + 2 * i];
                        comp_t *c = NULL;
                        for (int j = 0; j < d->nc; j++)
                            if (d->c[j].id == id)
                                c = &d->c[j];
                        for (int j = 0; j < i; j++)
                            if (sc[j] == c)
                                c = NULL;
                        if (!c || (t >> 4) > 3 || (t & 15) > 3) {
                            r = JPEG_EBADDATA;
                        } else {
                            c->td = t >> 4;
                            c->ta = t & 15;
                            if (ss == 0 && ah == 0 && !d->dc[c->td].present)
                                r = JPEG_EBADDATA;
                            if (ss > 0 && !d->ac[c->ta].present)
                                r = JPEG_EBADDATA;
                            sc[i] = c;
                        }
                    }
                    if (r == 0) {
                        const uint8_t *next = end;
                        r = decode_prog_scan(d, ns, sc, ss, se, ah, al, seg + n, end, &next);
                        if (r == 0 && ++d->prog_scans > JPEG_MAX_SCANS)
                            r = JPEG_EUNSUPPORTED;   /* each scan walks every block: no endless file */
                        if (r == 0) {
                            p = next;
                            continue;
                        }
                    }
                }
            } else {
                if (ns != d->nc) {
                    r = JPEG_EUNSUPPORTED;    /* one scan per component */
                } else if (n < 1 + 2 * ns + 3) {
                    r = JPEG_EBADDATA;
                } else {
                    for (int i = 0; i < ns && r == 0; i++) {
                        int id = seg[1 + 2 * i], t = seg[2 + 2 * i];
                        comp_t *c = NULL;
                        for (int j = 0; j < d->nc; j++)
                            if (d->c[j].id == id)
                                c = &d->c[j];
                        if (!c || (t >> 4) > 3 || (t & 15) > 3)
                            r = JPEG_EBADDATA;
                        else {
                            c->td = t >> 4;
                            c->ta = t & 15;
                            if (!d->dc[c->td].present || !d->ac[c->ta].present || !d->has_q[c->tq])
                                r = JPEG_EBADDATA;
                        }
                    }
                    if (r == 0) {
                        if (adobe == 0 && d->nc == 3)
                            d->rgb = 1;
                        ret = decode_scan(d, seg + n, end, min_w, min_h, out);
                    }
                }
                if (r != 0)
                    ret = r;
                prog_free(d);
                free(d);
                return ret;
            }
        }
        if (r != 0) {
            ret = r;
            break;
        }
        p = seg + n;
    }
    if (d->progressive && saw_eoi && d->prog_scans > 0) {
        if (adobe == 0 && d->nc == 3)
            d->rgb = 1;
        ret = render_progressive(d, min_w, min_h, out);
    }
    prog_free(d);
    free(d);
    return ret;
}

static int last_error;

int jpeg_decode_file(const char *path, int min_w, int min_h, cover_img_t *out)
{
    out->w = out->h = 0;
    out->px = NULL;
    last_error = JPEG_EBADDATA;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    uint8_t *data = NULL;
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        size = ftell(f);
    if (size > 0 && size <= JPEG_MAX_FILE && fseek(f, 0, SEEK_SET) == 0) {
        data = malloc((size_t)size);
        if (data && fread(data, 1, (size_t)size, f) != (size_t)size) {
            free(data);
            data = NULL;
        }
    } else if (size > JPEG_MAX_FILE) {
        last_error = JPEG_EUNSUPPORTED;
    }
    fclose(f);
    if (!data)
        return -1;
    last_error = jpeg_decode(data, (size_t)size, min_w, min_h, out);
    free(data);
    return last_error == JPEG_OK ? 0 : -1;
}

int jpeg_last_error(void)
{
    return last_error;
}
