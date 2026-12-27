#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PNG_MAX_DIM 2048
#define PNG_MAX_FILE (8 * 1024 * 1024)
/* Peak heap of one decode (inflated rows + output pixels). 16-bit RGBA at
 * 2048x2048 needed ~50 MB on the host; the V1 has ~27 MB free. */
#define PNG_MAX_MEM (16u * 1024 * 1024)

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* ---- DEFLATE (RFC 1951) ---- */

typedef struct {
    const uint8_t *src, *end;
    uint32_t bitbuf;
    int bitcnt;
} bs_t;

static int bs_need(bs_t *b, int n)
{
    while (b->bitcnt < n) {
        if (b->src >= b->end)
            return 0;
        b->bitbuf |= (uint32_t)(*b->src++) << b->bitcnt;
        b->bitcnt += 8;
    }
    return 1;
}

static int bs_read(bs_t *b, int n, uint32_t *out)
{
    if (n == 0) {
        *out = 0;
        return 1;
    }
    if (!bs_need(b, n))
        return 0;
    *out = b->bitbuf & ((1u << n) - 1u);
    b->bitbuf >>= n;
    b->bitcnt -= n;
    return 1;
}

static void bs_align(bs_t *b)
{
    int drop = b->bitcnt & 7;
    b->bitbuf >>= drop;
    b->bitcnt -= drop;
}

#define MAXBITS 15
#define MAXSYM 288

typedef struct {
    uint16_t count[MAXBITS + 1];
    uint16_t sym[MAXSYM];
} dhuff_t;

static int dhuff_build(dhuff_t *h, const uint8_t *lens, int n)
{
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) {
        if (lens[i] > MAXBITS)
            return 0;
        h->count[lens[i]]++;
    }
    if (h->count[0] == n)
        return 1;
    int left = 1;
    for (int len = 1; len <= MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0)
            return 0;
    }
    uint16_t offs[MAXBITS + 1];
    offs[1] = 0;
    for (int len = 1; len < MAXBITS; len++)
        offs[len + 1] = offs[len] + h->count[len];
    for (int i = 0; i < n; i++) {
        if (lens[i] != 0)
            h->sym[offs[lens[i]]++] = (uint16_t)i;
    }
    return 1;
}

static int dhuff_decode(bs_t *b, const dhuff_t *h, int *out)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= MAXBITS; len++) {
        uint32_t bit;
        if (!bs_read(b, 1, &bit))
            return 0;
        code |= (int)bit;
        int c = h->count[len];
        if (code - c < first) {
            *out = h->sym[index + (code - first)];
            return 1;
        }
        index += c;
        first += c;
        first <<= 1;
        code <<= 1;
    }
    return 0;
}

static int inflate_zlib(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap,
                        size_t *dst_out)
{
    if (src_len < 6)
        return -1;
    uint8_t cmf = src[0], flg = src[1];
    if ((cmf & 0x0F) != 8 || (((uint32_t)cmf << 8 | flg) % 31) != 0)
        return -1;
    if (flg & 0x20)
        return -1; /* preset dict unsupported */

    bs_t b = {src + 2, src + src_len - 4, 0, 0};
    size_t pos = 0;
    int bfinal = 0;

    static const uint16_t len_base[29] = {
        3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
    };
    static const uint8_t len_ext[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
        2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
    };
    static const uint16_t dist_base[30] = {
        1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
    };
    static const uint8_t dist_ext[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
        6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
    };
    static const uint8_t cl_order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
    };

    while (!bfinal) {
        uint32_t hdr, btype;
        if (!bs_read(&b, 1, &hdr) || !bs_read(&b, 2, &btype))
            return -1;
        bfinal = (int)hdr;
        if (btype == 0) {
            bs_align(&b);
            if (b.end - b.src < 4)
                return -1;
            uint16_t len = (uint16_t)(b.src[0] | (b.src[1] << 8));
            uint16_t nlen = (uint16_t)(b.src[2] | (b.src[3] << 8));
            b.src += 4;
            if ((uint16_t)~len != nlen || (size_t)(b.end - b.src) < len || pos + len > dst_cap)
                return -1;
            memcpy(dst + pos, b.src, len);
            b.src += len;
            pos += len;
            continue;
        }
        if (btype == 3)
            return -1;

        dhuff_t lit_h, dist_h;
        if (btype == 1) {
            uint8_t ll[288], dl[32];
            for (int i = 0; i <= 143; i++) ll[i] = 8;
            for (int i = 144; i <= 255; i++) ll[i] = 9;
            for (int i = 256; i <= 279; i++) ll[i] = 7;
            for (int i = 280; i <= 287; i++) ll[i] = 8;
            for (int i = 0; i < 32; i++) dl[i] = 5;
            if (!dhuff_build(&lit_h, ll, 288) || !dhuff_build(&dist_h, dl, 32))
                return -1;
        } else {
            uint32_t hlit_v, hdist_v, hclen_v;
            if (!bs_read(&b, 5, &hlit_v) || !bs_read(&b, 5, &hdist_v) || !bs_read(&b, 4, &hclen_v))
                return -1;
            int hlit = (int)hlit_v + 257;
            int hdist = (int)hdist_v + 1;
            int hclen = (int)hclen_v + 4;
            if (hlit > 286 || hdist > 30)
                return -1;
            uint8_t cl_lens[19] = {0};
            for (int i = 0; i < hclen; i++) {
                uint32_t v;
                if (!bs_read(&b, 3, &v))
                    return -1;
                cl_lens[cl_order[i]] = (uint8_t)v;
            }
            dhuff_t cl_h;
            if (!dhuff_build(&cl_h, cl_lens, 19))
                return -1;
            uint8_t lens[286 + 32];
            int idx = 0, total = hlit + hdist;
            while (idx < total) {
                int sym;
                if (!dhuff_decode(&b, &cl_h, &sym))
                    return -1;
                if (sym < 16) {
                    lens[idx++] = (uint8_t)sym;
                } else {
                    int rep = 0;
                    uint8_t val = 0;
                    uint32_t ex = 0;
                    if (sym == 16) {
                        if (idx == 0 || !bs_read(&b, 2, &ex))
                            return -1;
                        val = lens[idx - 1];
                        rep = 3 + (int)ex;
                    } else if (sym == 17) {
                        if (!bs_read(&b, 3, &ex))
                            return -1;
                        rep = 3 + (int)ex;
                    } else {
                        if (!bs_read(&b, 7, &ex))
                            return -1;
                        rep = 11 + (int)ex;
                    }
                    if (idx + rep > total)
                        return -1;
                    while (rep-- > 0)
                        lens[idx++] = val;
                }
            }
            if (!dhuff_build(&lit_h, lens, hlit) || !dhuff_build(&dist_h, lens + hlit, hdist))
                return -1;
        }

        for (;;) {
            int sym;
            if (!dhuff_decode(&b, &lit_h, &sym))
                return -1;
            if (sym < 256) {
                if (pos >= dst_cap)
                    return -1;
                dst[pos++] = (uint8_t)sym;
            } else if (sym == 256) {
                break;
            } else {
                int li = sym - 257;
                if (li < 0 || li >= 29)
                    return -1;
                uint32_t ex;
                if (!bs_read(&b, len_ext[li], &ex))
                    return -1;
                size_t mlen = (size_t)len_base[li] + ex;
                int dsym;
                if (!dhuff_decode(&b, &dist_h, &dsym) || dsym >= 30)
                    return -1;
                if (!bs_read(&b, dist_ext[dsym], &ex))
                    return -1;
                size_t dist = (size_t)dist_base[dsym] + ex;
                if (dist == 0 || dist > pos || pos + mlen > dst_cap)
                    return -1;
                for (size_t k = 0; k < mlen; k++)
                    dst[pos + k] = dst[pos - dist + k];
                pos += mlen;
            }
        }
    }
    *dst_out = pos;
    return 0;
}

/* ---- PNG unfiltering & pixel conversion ---- */

static int paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}

static int unfilter(uint8_t *raw, int h, int bpp, size_t row_bytes)
{
    size_t stride = 1 + row_bytes;
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * stride;
        uint8_t f = row[0];
        uint8_t *cur = row + 1;
        const uint8_t *prev = y > 0 ? cur - stride : NULL;
        if (f > 4)
            return -1;
        for (size_t i = 0; i < row_bytes; i++) {
            int a = i >= (size_t)bpp ? cur[i - bpp] : 0;
            int b = prev ? prev[i] : 0;
            int c = (prev && i >= (size_t)bpp) ? prev[i - bpp] : 0;
            uint8_t x = cur[i];
            if (f == 1)
                x = (uint8_t)(x + a);
            else if (f == 2)
                x = (uint8_t)(x + b);
            else if (f == 3)
                x = (uint8_t)(x + ((a + b) >> 1));
            else if (f == 4)
                x = (uint8_t)(x + paeth(a, b, c));
            cur[i] = x;
        }
    }
    return 0;
}

static uint32_t sample_px(const uint8_t *row, int x, int ctype, int depth,
                          const uint8_t plte[256][3], int nplte)
{
    uint32_t r = 0, g = 0, b = 0, a = 255;
    if (depth < 8) {
        int ppb = 8 / depth;
        int shift = (ppb - 1 - (x % ppb)) * depth;
        unsigned v = (row[x / ppb] >> shift) & ((1u << depth) - 1u);
        if (ctype == 3) {
            if ((int)v < nplte) {
                r = plte[v][0]; g = plte[v][1]; b = plte[v][2];
            }
        } else {
            unsigned maxv = (1u << depth) - 1u;
            r = g = b = (v * 255u + maxv / 2u) / maxv;
        }
    } else if (depth == 8) {
        if (ctype == 0) {
            r = g = b = row[x];
        } else if (ctype == 2) {
            const uint8_t *p = row + x * 3;
            r = p[0]; g = p[1]; b = p[2];
        } else if (ctype == 3) {
            uint8_t idx = row[x];
            if (idx < nplte) {
                r = plte[idx][0]; g = plte[idx][1]; b = plte[idx][2];
            }
        } else if (ctype == 4) {
            const uint8_t *p = row + x * 2;
            r = g = b = p[0]; a = p[1];
        } else if (ctype == 6) {
            const uint8_t *p = row + x * 4;
            r = p[0]; g = p[1]; b = p[2]; a = p[3];
        }
    } else { /* 16-bit: take high byte */
        if (ctype == 0) {
            r = g = b = row[x * 2];
        } else if (ctype == 2) {
            const uint8_t *p = row + x * 6;
            r = p[0]; g = p[2]; b = p[4];
        } else if (ctype == 4) {
            const uint8_t *p = row + x * 4;
            r = g = b = p[0]; a = p[2];
        } else if (ctype == 6) {
            const uint8_t *p = row + x * 8;
            r = p[0]; g = p[2]; b = p[4]; a = p[6];
        }
    }
    if (a < 255) {
        r = (r * a + 127) / 255;
        g = (g * a + 127) / 255;
        b = (b * a + 127) / 255;
    }
    return (r << 16) | (g << 8) | b;
}

static size_t pass_row_bytes(int pw, int ch, int depth)
{
    uint64_t bits = (uint64_t)pw * (uint64_t)ch * (uint64_t)depth;
    return (size_t)((bits + 7) / 8);
}

int png_decode(const uint8_t *data, size_t size, int min_w, int min_h, cover_img_t *out)
{
    (void)min_w;
    (void)min_h;
    if (!data || !out)
        return -1;
    out->w = out->h = 0;
    out->px = NULL;

    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (size < 8 + 12 + 13 || memcmp(data, sig, 8) != 0)
        return -1;

    int have_ihdr = 0, have_iend = 0;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0;
    uint8_t plte[256][3];
    int nplte = 0;
    uint8_t *idat = NULL;
    size_t idat_len = 0, idat_cap = 0;

    size_t pos = 8;
    while (pos + 12 <= size) {
        uint32_t clen = be32(data + pos);
        const uint8_t *tag = data + pos + 4;
        if (clen > size - pos - 12)
            goto fail;
        const uint8_t *body = data + pos + 8;

        if (memcmp(tag, "IHDR", 4) == 0) {
            if (have_ihdr || clen != 13)
                goto fail;
            uint32_t uw = be32(body), uh = be32(body + 4);
            if (uw == 0 || uh == 0 || uw > PNG_MAX_DIM || uh > PNG_MAX_DIM ||
                (uint64_t)uw * uh > 4096ull * 1024ull)
                goto fail;
            w = (int)uw;
            h = (int)uh;
            depth = body[8];
            ctype = body[9];
            if (body[10] != 0 || body[11] != 0 || body[12] > 1)
                goto fail;
            interlace = body[12];
            int valid = (ctype == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) ||
                        ((ctype == 2 || ctype == 4 || ctype == 6) && (depth == 8 || depth == 16)) ||
                        (ctype == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8));
            if (!valid)
                goto fail;
            have_ihdr = 1;
        } else if (memcmp(tag, "PLTE", 4) == 0) {
            if (!have_ihdr || (clen % 3) != 0 || clen > 256 * 3)
                goto fail;
            nplte = (int)(clen / 3);
            for (int i = 0; i < nplte; i++) {
                plte[i][0] = body[i * 3];
                plte[i][1] = body[i * 3 + 1];
                plte[i][2] = body[i * 3 + 2];
            }
        } else if (memcmp(tag, "IDAT", 4) == 0) {
            if (!have_ihdr)
                goto fail;
            if (clen > PNG_MAX_FILE || idat_len + clen > PNG_MAX_FILE)
                goto fail;
            if (idat_len + clen > idat_cap) {
                size_t ncap = idat_cap ? idat_cap * 2 : 4096;
                while (ncap < idat_len + clen)
                    ncap *= 2;
                uint8_t *nb = realloc(idat, ncap);
                if (!nb)
                    goto fail;
                idat = nb;
                idat_cap = ncap;
            }
            memcpy(idat + idat_len, body, clen);
            idat_len += clen;
        } else if (memcmp(tag, "IEND", 4) == 0) {
            have_iend = 1;
            break;
        }
        pos += 12 + clen;
    }

    if (!have_ihdr || !have_iend || idat_len == 0 || (ctype == 3 && nplte == 0))
        goto fail;

    static const uint8_t ch_of[7] = {1, 0, 3, 1, 2, 0, 4};
    int ch = ch_of[ctype];
    int bpp = (ch * depth + 7) / 8;

    static const int a7_x0[7] = {0, 4, 0, 2, 0, 1, 0};
    static const int a7_dx[7] = {8, 8, 4, 4, 2, 2, 1};
    static const int a7_y0[7] = {0, 0, 4, 0, 2, 0, 1};
    static const int a7_dy[7] = {8, 8, 8, 4, 4, 2, 2};

    size_t raw_need = 0;
    if (!interlace) {
        raw_need = (1 + pass_row_bytes(w, ch, depth)) * (size_t)h;
    } else {
        for (int p = 0; p < 7; p++) {
            int pw = w > a7_x0[p] ? (w - a7_x0[p] + a7_dx[p] - 1) / a7_dx[p] : 0;
            int ph = h > a7_y0[p] ? (h - a7_y0[p] + a7_dy[p] - 1) / a7_dy[p] : 0;
            if (pw > 0 && ph > 0)
                raw_need += (1 + pass_row_bytes(pw, ch, depth)) * (size_t)ph;
        }
    }

    if (raw_need > PNG_MAX_MEM || (size_t)w * h * 4 > PNG_MAX_MEM - raw_need)
        goto fail;   /* no cover rather than the player killed for memory */
    uint8_t *raw = malloc(raw_need ? raw_need : 1);
    if (!raw)
        goto fail;
    size_t got = 0;
    if (inflate_zlib(idat, idat_len, raw, raw_need, &got) != 0 || got != raw_need) {
        free(raw);
        goto fail;
    }
    free(idat);
    idat = NULL;

    uint32_t *px = malloc((size_t)w * h * sizeof *px);
    if (!px) {
        free(raw);
        goto fail;
    }

    if (!interlace) {
        size_t rb = pass_row_bytes(w, ch, depth);
        if (unfilter(raw, h, bpp, rb) != 0) {
            free(px);
            free(raw);
            goto fail;
        }
        for (int y = 0; y < h; y++) {
            const uint8_t *row = raw + (size_t)y * (1 + rb) + 1;
            uint32_t *dst = px + (size_t)y * w;
            for (int x = 0; x < w; x++)
                dst[x] = sample_px(row, x, ctype, depth, plte, nplte);
        }
    } else {
        size_t off = 0;
        for (int p = 0; p < 7; p++) {
            int pw = w > a7_x0[p] ? (w - a7_x0[p] + a7_dx[p] - 1) / a7_dx[p] : 0;
            int ph = h > a7_y0[p] ? (h - a7_y0[p] + a7_dy[p] - 1) / a7_dy[p] : 0;
            if (pw == 0 || ph == 0)
                continue;
            size_t rb = pass_row_bytes(pw, ch, depth);
            if (unfilter(raw + off, ph, bpp, rb) != 0) {
                free(px);
                free(raw);
                goto fail;
            }
            for (int py = 0; py < ph; py++) {
                const uint8_t *row = raw + off + (size_t)py * (1 + rb) + 1;
                int y = a7_y0[p] + py * a7_dy[p];
                for (int px_i = 0; px_i < pw; px_i++) {
                    int x = a7_x0[p] + px_i * a7_dx[p];
                    px[(size_t)y * w + x] = sample_px(row, px_i, ctype, depth, plte, nplte);
                }
            }
            off += (1 + rb) * (size_t)ph;
        }
    }

    free(raw);
    out->w = w;
    out->h = h;
    out->px = px;
    return 0;

fail:
    free(idat);
    return -1;
}

int png_decode_file(const char *path, int min_w, int min_h, cover_img_t *out)
{
    if (!path || !out)
        return -1;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    long sz = ftell(f);
    if (sz <= 0 || sz > PNG_MAX_FILE) {
        fclose(f);
        return -1;
    }
    rewind(f);
    uint8_t *buf = malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    int rc = png_decode(buf, (size_t)sz, min_w, min_h, out);
    free(buf);
    return rc;
}
