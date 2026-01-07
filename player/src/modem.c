#include "modem.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "eq.h"    /* eq_cos, for the one-time wave table (no libm) */

#define PI 3.14159265358979323846

/* ---- one-time cosine table, Q15, one full period of VIS_N ---- */
static int16_t costab[VIS_N];
static int ready;

static void modem_init(void)
{
    if (ready)
        return;
    for (int k = 0; k < VIS_N; k++) {
        double a = 2 * PI * k / VIS_N;
        double c = eq_cos(a);
        costab[k] = (int16_t)(c * 32767 + (c < 0 ? -0.5 : 0.5));
    }
    ready = 1;
}

/* ---- CRC-16/CCITT (poly 0x1021, init 0xFFFF, MSB first) ---- */
uint16_t modem_crc16(const uint8_t *data, unsigned len)
{
    uint16_t crc = 0xFFFF;
    for (unsigned i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

/* ---- SECDED Hamming(8,4): 4 data bits -> 8 coded bits ----
 * Inner Hamming(7,4) (positions p1 p2 d1 p3 d2 d3 d4), then an overall parity
 * bit so a double error is detected. Layout of the returned byte:
 *   bit7..bit1 = the 7-bit codeword (pos1..pos7), bit0 = overall parity. */
static int parity7(unsigned v) /* parity of the low 7 bits */
{
    v &= 0x7f;
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return v & 1;
}

uint8_t modem_hamming_encode(uint8_t nibble)
{
    int d1 = nibble & 1, d2 = (nibble >> 1) & 1, d3 = (nibble >> 2) & 1, d4 = (nibble >> 3) & 1;
    int p1 = d1 ^ d2 ^ d4;
    int p2 = d1 ^ d3 ^ d4;
    int p3 = d2 ^ d3 ^ d4;
    /* pos1..pos7 = p1 p2 d1 p3 d2 d3 d4, packed MSB(pos1)..LSB(pos7). */
    unsigned c7 = (unsigned)(p1 << 6 | p2 << 5 | d1 << 4 | p3 << 3 | d2 << 2 | d3 << 1 | d4);
    int overall = parity7(c7);
    return (uint8_t)((c7 << 1) | (unsigned)overall);
}

int modem_hamming_decode(uint8_t code8, uint8_t *nibble_out)
{
    unsigned c7 = (code8 >> 1) & 0x7f;
    int overall_rx = code8 & 1;
    int r1 = (c7 >> 6) & 1, r2 = (c7 >> 5) & 1, r3 = (c7 >> 4) & 1, r4 = (c7 >> 3) & 1;
    int r5 = (c7 >> 2) & 1, r6 = (c7 >> 1) & 1, r7 = c7 & 1;
    int s1 = r1 ^ r3 ^ r5 ^ r7;
    int s2 = r2 ^ r3 ^ r6 ^ r7;
    int s3 = r4 ^ r5 ^ r6 ^ r7;
    int e = s1 | (s2 << 1) | (s3 << 2);           /* 1..7 = error position */
    int p = parity7(c7) ^ overall_rx;             /* 1 = odd number of flips */
    int rc = 0;
    if (p) {
        /* odd errors: a single error, correctable. */
        if (e >= 1 && e <= 7) {
            c7 ^= 1u << (7 - e);                   /* flip pos e (pos1 = bit6) */
            r3 = (c7 >> 4) & 1; r5 = (c7 >> 2) & 1; r6 = (c7 >> 1) & 1; r7 = c7 & 1;
        }
        rc = 1;                                    /* corrected (parity bit if e==0) */
    } else if (e != 0) {
        rc = -1;                                   /* even errors with nonzero syndrome: double */
    }
    if (nibble_out)
        *nibble_out = (uint8_t)(r3 | (r5 << 1) | (r6 << 2) | (r7 << 3));
    return rc;
}

/* ---- bit buffer ---- */
typedef struct { uint8_t *buf; unsigned cap_bits; unsigned n; } bitw_t;

static void bw_put(bitw_t *w, int bit)
{
    if (w->n >= w->cap_bits)
        return;
    unsigned byte = w->n >> 3, off = 7 - (w->n & 7);
    if (bit)
        w->buf[byte] |= (uint8_t)(1u << off);
    else
        w->buf[byte] &= (uint8_t)~(1u << off);
    w->n++;
}

static void bw_put_bits(bitw_t *w, unsigned value, int nbits)
{
    for (int i = nbits - 1; i >= 0; i--)
        bw_put(w, (int)((value >> i) & 1));
}

static void bw_put_byte_coded(bitw_t *w, uint8_t byte)
{
    bw_put_bits(w, modem_hamming_encode(byte >> 4), 8);
    bw_put_bits(w, modem_hamming_encode(byte & 0xf), 8);
}

/* ---- framing sizes ---- */
static unsigned frame_bits(unsigned len)
{
    /* preamble + sync + SECDED(16 bits) over (len + 1 + 2) bytes */
    return MODEM_PREAMBLE_BITS + 16u + 16u * (len + 3u);
}

unsigned modem_frame_frames(unsigned len)
{
    if (len > MODEM_MAX_PAYLOAD)
        return 0;
    return frame_bits(len) * MODEM_SYM;
}

void modem_default_cfg(modem_cfg_t *c)
{
    c->rate = 48000;
    c->bin_mark = 64;    /* 1500.0 Hz at 48 kHz */
    c->bin_space = 43;   /* 1007.8 Hz */
    c->amp = 9000;       /* ~ -11 dBFS */
}

/* Fills one symbol (MODEM_SYM stereo frames) with the tone for `bin`. */
static void put_symbol(const modem_cfg_t *c, int bin, int16_t *out)
{
    int amp = c->amp;
    if (amp < 1) amp = 1;
    if (amp > 32767) amp = 32767;
    for (int n = 0; n < MODEM_SYM; n++) {
        unsigned k = ((unsigned)bin * (unsigned)n) & (VIS_N - 1);
        int v = (amp * costab[k]) >> 15;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out[n * 2] = (int16_t)v;
        out[n * 2 + 1] = (int16_t)v;
    }
}

#define MODEM_MAX_BITBUF ((16u + MODEM_PREAMBLE_BITS + 16u * (3u + MODEM_MAX_PAYLOAD) + 7u) / 8u + 1u)

static unsigned build_frame_bits(const uint8_t *data, unsigned len,
                                 uint8_t bits[MODEM_MAX_BITBUF])
{
    /* Build the body byte stream: [len][payload...][crc hi][crc lo]. */
    uint8_t body[1 + MODEM_MAX_PAYLOAD + 2];
    body[0] = (uint8_t)len;
    for (unsigned i = 0; i < len; i++)
        body[1 + i] = data[i];
    uint16_t crc = modem_crc16(body, 1 + len);
    body[1 + len] = (uint8_t)(crc >> 8);
    body[2 + len] = (uint8_t)(crc & 0xff);

    memset(bits, 0, MODEM_MAX_BITBUF);
    bitw_t w = {bits, MODEM_MAX_BITBUF * 8u, 0};
    for (unsigned i = 0; i < MODEM_PREAMBLE_BITS; i++)
        bw_put(&w, (i & 1) == 0 ? 1 : 0);          /* 1010... */
    bw_put_bits(&w, MODEM_SYNC, 16);
    for (unsigned i = 0; i < 1u + len + 2u; i++)
        bw_put_byte_coded(&w, body[i]);
    return w.n;
}

unsigned modem_modulate(const modem_cfg_t *c, const uint8_t *data, unsigned len,
                        int16_t *out, unsigned out_cap_frames)
{
    if (!c || len > MODEM_MAX_PAYLOAD || (!data && len))
        return 0;
    unsigned need = modem_frame_frames(len);
    if (need == 0 || need > out_cap_frames || !out)
        return 0;
    modem_init();

    static uint8_t bits[MODEM_MAX_BITBUF];
    unsigned nbits = build_frame_bits(data, len, bits);

    /* Modulate each bit as one symbol. */
    for (unsigned i = 0; i < nbits; i++) {
        unsigned byte = i >> 3, off = 7 - (i & 7);
        int bit = (bits[byte] >> off) & 1;
        put_symbol(c, bit ? c->bin_mark : c->bin_space, out + (size_t)i * MODEM_SYM * 2);
    }
    return nbits * MODEM_SYM;
}

unsigned modem_modulate_stream(const modem_cfg_t *c, const uint8_t *data, unsigned len,
                               modem_sink_fn sink, void *ctx)
{
    if (!c || !sink || len > MODEM_MAX_PAYLOAD || (!data && len))
        return 0;
    unsigned need = modem_frame_frames(len);
    if (need == 0)
        return 0;
    modem_init();

    static uint8_t bits[MODEM_MAX_BITBUF];
    static int16_t sym[MODEM_SYM * 2];
    unsigned nbits = build_frame_bits(data, len, bits);
    for (unsigned i = 0; i < nbits; i++) {
        unsigned byte = i >> 3, off = 7 - (i & 7);
        int bit = (bits[byte] >> off) & 1;
        put_symbol(c, bit ? c->bin_mark : c->bin_space, sym);
        if (sink(sym, MODEM_SYM, ctx) != 0)
            return 0;
    }
    return nbits * MODEM_SYM;
}

static void trim_copy(const char *src, size_t len, char *dst, size_t cap)
{
    while (len > 0 && (*src == ' ' || *src == '\t' || *src == '\r')) {
        src++;
        len--;
    }
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t' || src[len - 1] == '\r'))
        len--;
    if (cap == 0)
        return;
    if (len >= cap)
        len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

int modem_parse_messages(const char *text, modem_msg_t *out, int max_out)
{
    if (!text || !out || max_out <= 0)
        return 0;
    if ((unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text += 3;

    int count = 0;
    const char *p = text;
    while (*p && count < max_out) {
        const char *eol = strchr(p, '\n');
        size_t lraw = eol ? (size_t)(eol - p) : strlen(p);
        const char *next = eol ? eol + 1 : p + lraw;

        const char *s = p;
        size_t slen = lraw;
        while (slen > 0 && (*s == ' ' || *s == '\t' || *s == '\r')) {
            s++;
            slen--;
        }
        while (slen > 0 && (s[slen - 1] == ' ' || s[slen - 1] == '\t' || s[slen - 1] == '\r'))
            slen--;
        p = next;
        if (slen == 0 || s[0] == '#')
            continue;

        modem_msg_t m;
        memset(&m, 0, sizeof m);
        const char *sep = NULL;
        for (size_t i = 0; i < slen; i++) {
            if (s[i] == '|' || s[i] == '\t') {
                sep = s + i;
                break;
            }
        }
        if (sep) {
            trim_copy(s, (size_t)(sep - s), m.label, sizeof m.label);
            trim_copy(sep + 1, slen - (size_t)(sep - s) - 1u, m.text, sizeof m.text);
        } else {
            trim_copy(s, slen, m.text, sizeof m.text);
        }
        if (!m.text[0])
            continue;
        if (!m.label[0])
            snprintf(m.label, sizeof m.label, "Msg %d", count + 1);
        out[count++] = m;
    }
    return count;
}

int modem_load_card(const char *card_root, modem_msg_t *out, int max_out)
{
    if (!card_root || !*card_root || !out || max_out <= 0)
        return -1;
    char fpath[768];
    snprintf(fpath, sizeof fpath, "%s/modem.txt", card_root);
    FILE *f = fopen(fpath, "rb");
    if (!f)
        return -1;
    char *buf = (char *)malloc(32768u);
    if (!buf) {
        fclose(f);
        return -1;
    }
    size_t rd = fread(buf, 1, 32767u, f);
    buf[rd] = '\0';
    fclose(f);
    int n = modem_parse_messages(buf, out, max_out);
    free(buf);
    return n;
}

unsigned modem_stereo_to_mono(const int16_t *stereo, unsigned frames,
                              int16_t *mono, unsigned cap)
{
    unsigned n = frames < cap ? frames : cap;
    for (unsigned i = 0; i < n; i++)
        mono[i] = stereo[i * 2];
    return n;
}

/* ---- demod ---- */
static int32_t re_work[VIS_N], im_work[VIS_N];

/* One symbol at sample `s`: 1 if the mark bin holds more energy than space.
 * Also returns the two energies for confidence, if asked. */
static int symbol_bit(const modem_cfg_t *c, const int16_t *in, unsigned nsamp, unsigned s,
                      int64_t *e_mark, int64_t *e_space)
{
    if (s + MODEM_SYM > nsamp) {
        if (e_mark) *e_mark = 0;
        if (e_space) *e_space = 0;
        return -1;
    }
    for (int i = 0; i < VIS_N; i++) {
        re_work[i] = in[s + (unsigned)i];
        im_work[i] = 0;
    }
    vis_fft(re_work, im_work);
    int bm = c->bin_mark, bs = c->bin_space;
    int64_t em = (int64_t)re_work[bm] * re_work[bm] + (int64_t)im_work[bm] * im_work[bm];
    int64_t es = (int64_t)re_work[bs] * re_work[bs] + (int64_t)im_work[bs] * im_work[bs];
    if (e_mark) *e_mark = em;
    if (e_space) *e_space = es;
    return em > es ? 1 : 0;
}

/* Reads a SECDED byte (16 symbols) at `s`. Returns the byte; adds to counters. */
static uint8_t read_byte(const modem_cfg_t *c, const int16_t *in, unsigned nsamp,
                         unsigned s, unsigned *corrected, unsigned *bad)
{
    uint8_t code_hi = 0, code_lo = 0;
    for (int i = 0; i < 8; i++)
        code_hi = (uint8_t)((code_hi << 1) | (symbol_bit(c, in, nsamp, s + (unsigned)i * MODEM_SYM, 0, 0) & 1));
    for (int i = 0; i < 8; i++)
        code_lo = (uint8_t)((code_lo << 1) | (symbol_bit(c, in, nsamp, s + (unsigned)(8 + i) * MODEM_SYM, 0, 0) & 1));
    uint8_t hi = 0, lo = 0;
    int rh = modem_hamming_decode(code_hi, &hi);
    int rl = modem_hamming_decode(code_lo, &lo);
    if (rh == 1) (*corrected)++;
    if (rl == 1) (*corrected)++;
    if (rh < 0) (*bad)++;
    if (rl < 0) (*bad)++;
    return (uint8_t)((hi << 4) | lo);
}

/* Matches the 16-bit sync word at symbol start `s0` (the sync begins after the
 * preamble). Returns 1 on an exact match. */
static int sync_at(const modem_cfg_t *c, const int16_t *in, unsigned nsamp, unsigned s0)
{
    unsigned s = s0 + (unsigned)MODEM_PREAMBLE_BITS * MODEM_SYM;
    unsigned got = 0;
    for (int i = 0; i < 16; i++) {
        int b = symbol_bit(c, in, nsamp, s + (unsigned)i * MODEM_SYM, 0, 0);
        if (b < 0)
            return 0;
        got = (got << 1) | (unsigned)b;
    }
    return got == (MODEM_SYNC & 0xffffu);
}

/* Decodes the body from frame start `s0`. Returns payload length or -1. */
static int decode_from(const modem_cfg_t *c, const int16_t *in, unsigned nsamp, unsigned s0,
                       uint8_t *out, unsigned cap, modem_rx_t *rx)
{
    unsigned body0 = s0 + (unsigned)(MODEM_PREAMBLE_BITS + 16) * MODEM_SYM;
    unsigned corrected = 0, bad = 0;
    uint8_t len = read_byte(c, in, nsamp, body0, &corrected, &bad);
    if (len > MODEM_MAX_PAYLOAD)
        return -1;
    /* Enough samples for the whole frame? */
    if (s0 + frame_bits(len) * MODEM_SYM > nsamp)
        return -1;
    uint8_t body[1 + MODEM_MAX_PAYLOAD + 2];
    body[0] = len;
    for (unsigned i = 0; i < (unsigned)len + 2u; i++)
        body[1 + i] = read_byte(c, in, nsamp, body0 + (unsigned)(1 + i) * 16u * MODEM_SYM, &corrected, &bad);
    uint16_t crc_rx = (uint16_t)(body[1 + len] << 8 | body[2 + len]);
    uint16_t crc_calc = modem_crc16(body, 1u + len);
    int ok = (crc_rx == crc_calc);
    if (rx) {
        rx->crc_ok = ok;
        rx->sync_found = 1;
        rx->start = s0;
        rx->corrected = corrected;
        rx->bad_blocks = bad;
    }
    if (!ok)
        return -1;
    unsigned n = len < cap ? len : cap;
    for (unsigned i = 0; i < n; i++)
        out[i] = body[1 + i];
    return (int)len;
}

int modem_demodulate(const modem_cfg_t *c, const int16_t *in, unsigned nsamp,
                     uint8_t *out, unsigned cap, modem_rx_t *rx)
{
    if (rx) { memset(rx, 0, sizeof *rx); }
    if (!c || !in || !out)
        return -1;
    modem_init();
    unsigned min_frame = frame_bits(0) * MODEM_SYM;    /* shortest possible */
    if (nsamp < min_frame)
        return -1;

    /* Onset: cheap sum-of-squares over hops, to bound the sync search. */
    unsigned hop = MODEM_SYM / 4;
    int64_t emax = 0;
    unsigned wmax = (nsamp - MODEM_SYM) / hop;
    for (unsigned w = 0; w <= wmax; w++) {
        unsigned s = w * hop;
        int64_t e = 0;
        for (int i = 0; i < MODEM_SYM; i += 4) {        /* sparse sum: fast, enough for onset */
            int v = in[s + (unsigned)i];
            e += (int64_t)v * v;
        }
        if (e > emax)
            emax = e;
    }
    int64_t thresh = emax / 4;
    unsigned onset = 0, found_onset = 0;
    for (unsigned w = 0; w <= wmax; w++) {
        unsigned s = w * hop;
        int64_t e = 0;
        for (int i = 0; i < MODEM_SYM; i += 4) {
            int v = in[s + (unsigned)i];
            e += (int64_t)v * v;
        }
        if (e >= thresh) { onset = s; found_onset = 1; break; }
    }

    /* Search window for the frame start (preamble). The onset hop is within
     * one symbol of the true start, so a couple of symbols of slack is plenty. */
    unsigned lo = 0, hi = nsamp - min_frame;
    if (found_onset) {
        lo = (onset > 2u * MODEM_SYM) ? onset - 2u * MODEM_SYM : 0;
        unsigned top = onset + MODEM_SYM;
        if (top < hi)
            hi = top;
    }
    unsigned step = 32;    /* 2048-sample symbols tolerate this coarse a grid */
    for (unsigned s0 = lo; s0 <= hi; s0 += step) {
        if (!sync_at(c, in, nsamp, s0))
            continue;
        int r = decode_from(c, in, nsamp, s0, out, cap, rx);
        if (r >= 0)
            return r;
    }
    return -1;
}
