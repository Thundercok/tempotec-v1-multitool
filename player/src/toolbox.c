#include "toolbox.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline uint32_t rotr32(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32u - n));
}

static inline uint32_t rotl32(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32u - n));
}

/* ---- 1. SHA-256 (FIPS 180-4) ---- */

static const uint32_t sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static void sha256_compress(uint32_t s[8], const uint8_t blk[64])
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)blk[i * 4] << 24) | ((uint32_t)blk[i * 4 + 1] << 16) |
               ((uint32_t)blk[i * 4 + 2] << 8) | (uint32_t)blk[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s[0], b = s[1], c = s[2], d = s[3];
    uint32_t e = s[4], f = s[5], g = s[6], h = s[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + sha256_k[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    s[0] += a; s[1] += b; s[2] += c; s[3] += d;
    s[4] += e; s[5] += f; s[6] += g; s[7] += h;
}

void v1_sha256_init(v1_sha256_ctx_t *ctx)
{
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
    ctx->total_len = 0;
    ctx->buf_len = 0;
}

void v1_sha256_update(v1_sha256_ctx_t *ctx, const uint8_t *data, size_t len)
{
    if (!ctx || (!data && len > 0))
        return;
    ctx->total_len += (uint64_t)len;
    size_t pos = 0;
    if (ctx->buf_len > 0) {
        size_t take = 64u - ctx->buf_len;
        if (take > len)
            take = len;
        memcpy(ctx->buf + ctx->buf_len, data, take);
        ctx->buf_len += take;
        pos += take;
        if (ctx->buf_len == 64u) {
            sha256_compress(ctx->state, ctx->buf);
            ctx->buf_len = 0;
        }
    }
    while (pos + 64u <= len) {
        sha256_compress(ctx->state, data + pos);
        pos += 64u;
    }
    if (pos < len) {
        ctx->buf_len = len - pos;
        memcpy(ctx->buf, data + pos, ctx->buf_len);
    }
}

void v1_sha256_final(v1_sha256_ctx_t *ctx, uint8_t out[32])
{
    uint8_t blk[64];
    memset(blk, 0, sizeof blk);
    if (ctx->buf_len > 0)
        memcpy(blk, ctx->buf, ctx->buf_len);
    blk[ctx->buf_len] = 0x80;
    if (ctx->buf_len >= 56u) {
        sha256_compress(ctx->state, blk);
        memset(blk, 0, sizeof blk);
    }
    uint64_t bits = ctx->total_len * 8ULL;
    for (int i = 0; i < 8; i++)
        blk[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    sha256_compress(ctx->state, blk);

    for (int i = 0; i < 8; i++) {
        out[i * 4]     = (uint8_t)(ctx->state[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        out[i * 4 + 3] = (uint8_t)ctx->state[i];
    }
    ctx->buf_len = 0;
}

void v1_sha256_final_hex(v1_sha256_ctx_t *ctx, char out_hex[65])
{
    static const char hex[] = "0123456789abcdef";
    uint8_t digest[32];
    v1_sha256_final(ctx, digest);
    for (int i = 0; i < 32; i++) {
        out_hex[i * 2]     = hex[digest[i] >> 4];
        out_hex[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    out_hex[64] = '\0';
}

int v1_sha256_file_hex(const char *path, char out_hex[65])
{
    if (!out_hex)
        return -1;
    out_hex[0] = '\0';
    if (!path || !path[0])
        return -1;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    v1_sha256_ctx_t ctx;
    v1_sha256_init(&ctx);
    uint8_t chunk[8192];
    for (;;) {
        size_t rd = fread(chunk, 1, sizeof chunk, f);
        if (rd > 0)
            v1_sha256_update(&ctx, chunk, rd);
        if (rd < sizeof chunk)
            break;
    }
    int io_err = ferror(f);
    fclose(f);
    if (io_err)
        return -1;
    v1_sha256_final_hex(&ctx, out_hex);
    return 0;
}

void v1_sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
    v1_sha256_ctx_t ctx;
    v1_sha256_init(&ctx);
    v1_sha256_update(&ctx, data, len);
    v1_sha256_final(&ctx, out);
}

void v1_sha256_hex(const uint8_t *data, size_t len, char out_hex[65])
{
    v1_sha256_ctx_t ctx;
    v1_sha256_init(&ctx);
    v1_sha256_update(&ctx, data, len);
    v1_sha256_final_hex(&ctx, out_hex);
}

void v1_hex_format_line(uint32_t offset, const uint8_t *bytes, size_t n,
                        char *out, size_t out_cap)
{
    if (!out || out_cap == 0)
        return;
    if (n > 8)
        n = 8;
    char hexpart[32];
    char ascpart[16];
    size_t hp = 0;
    for (size_t i = 0; i < 8; i++) {
        if (i < n) {
            snprintf(hexpart + hp, sizeof(hexpart) - hp, "%02X ", (unsigned)bytes[i]);
            ascpart[i] = (bytes[i] >= 0x20 && bytes[i] <= 0x7E) ? (char)bytes[i] : '.';
        } else {
            snprintf(hexpart + hp, sizeof(hexpart) - hp, "   ");
            ascpart[i] = ' ';
        }
        hp += 3;
    }
    ascpart[8] = '\0';
    snprintf(out, out_cap, "%08X  %s|%s|", (unsigned)offset, hexpart, ascpart);
}

/* ---- 2. SHA-1 + HMAC-SHA1 + Base32 + RFC 6238 TOTP ---- */

static void sha1_compress(uint32_t s[5], const uint8_t blk[64])
{
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)blk[i * 4] << 24) | ((uint32_t)blk[i * 4 + 1] << 16) |
               ((uint32_t)blk[i * 4 + 2] << 8) | (uint32_t)blk[i * 4 + 3];
    }
    for (int i = 16; i < 80; i++)
        w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = (b & c) | ((~b) & d);           k = 0x5A827999u; }
        else if (i < 40) { f = b ^ c ^ d;                      k = 0x6ED9EBA1u; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d);    k = 0x8F1BBCDCu; }
        else             { f = b ^ c ^ d;                      k = 0xCA62C1D6u; }
        uint32_t t = rotl32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rotl32(b, 30); b = a; a = t;
    }
    s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e;
}

static void sha1_calc(const uint8_t *data, size_t len, uint8_t out[20])
{
    uint32_t s[5] = {
        0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u
    };
    uint8_t blk[64];
    size_t pos = 0;
    while (pos + 64 <= len) {
        sha1_compress(s, data + pos);
        pos += 64;
    }
    size_t rem = len - pos;
    memset(blk, 0, sizeof blk);
    if (rem > 0)
        memcpy(blk, data + pos, rem);
    blk[rem] = 0x80;
    if (rem >= 56) {
        sha1_compress(s, blk);
        memset(blk, 0, sizeof blk);
    }
    uint64_t bits = (uint64_t)len * 8ULL;
    for (int i = 0; i < 8; i++)
        blk[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    sha1_compress(s, blk);
    for (int i = 0; i < 5; i++) {
        out[i * 4]     = (uint8_t)(s[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(s[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(s[i] >> 8);
        out[i * 4 + 3] = (uint8_t)s[i];
    }
}

static void hmac_sha1(const uint8_t *key, size_t key_len,
                      const uint8_t *msg, size_t msg_len, uint8_t out[20])
{
    uint8_t kblk[64];
    memset(kblk, 0, sizeof kblk);
    if (key_len > 64)
        sha1_calc(key, key_len, kblk);
    else if (key_len > 0)
        memcpy(kblk, key, key_len);

    uint8_t inner[64 + 64];
    if (msg_len > 64)
        msg_len = 64;
    for (int i = 0; i < 64; i++)
        inner[i] = kblk[i] ^ 0x36;
    if (msg_len > 0)
        memcpy(inner + 64, msg, msg_len);
    uint8_t ihash[20];
    sha1_calc(inner, 64 + msg_len, ihash);

    uint8_t outer[64 + 20];
    for (int i = 0; i < 64; i++)
        outer[i] = kblk[i] ^ 0x5C;
    memcpy(outer + 64, ihash, 20);
    sha1_calc(outer, sizeof outer, out);
}

int v1_base32_decode(const char *b32, uint8_t *out, size_t out_cap)
{
    if (!b32 || !out)
        return -1;
    uint32_t acc = 0;
    int bits = 0;
    size_t n = 0;
    for (const char *p = b32; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '-' || c == '=' || c == '\r' || c == '\n')
            continue;
        int v = -1;
        if (c >= 'A' && c <= 'Z')      v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a';
        else if (c >= '2' && c <= '7') v = (c - '2') + 26;
        else return -1;

        acc = (acc << 5) | (uint32_t)v;
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            if (n >= out_cap)
                return -1;
            out[n++] = (uint8_t)((acc >> bits) & 0xFFu);
        }
    }
    return (int)n;
}

int v1_totp_generate(const uint8_t *secret, size_t secret_len,
                     uint64_t unix_sec, uint32_t step_sec)
{
    if (!secret || secret_len == 0 || step_sec == 0)
        return -1;
    uint64_t counter = unix_sec / (uint64_t)step_sec;
    uint8_t msg[8];
    for (int i = 7; i >= 0; i--) {
        msg[i] = (uint8_t)(counter & 0xFFu);
        counter >>= 8;
    }
    uint8_t mac[20];
    hmac_sha1(secret, secret_len, msg, sizeof msg, mac);
    int off = mac[19] & 0x0F;
    uint32_t bin = ((uint32_t)(mac[off] & 0x7Fu) << 24) |
                   ((uint32_t)mac[off + 1] << 16) |
                   ((uint32_t)mac[off + 2] << 8) |
                   (uint32_t)mac[off + 3];
    return (int)(bin % 1000000u);
}

int v1_totp_clock_valid(int64_t unix_sec)
{
    return unix_sec >= V1_TOTP_MIN_VALID_EPOCH ? 1 : 0;
}

/* ---- 3. Audio-to-IR Stereo Half-Carrier Modulator & Preset Library ---- */

static const v1_ir_preset_t ir_presets[] = {
    /* Common TV IR Hex Presets (14) */
    { "LG TV Power",    "LG",       V1_IR_CAT_TV,   V1_IR_NEC,     0x0004u, 0x08u, 19000u, 38000u },
    { "LG TV Mute",     "LG",       V1_IR_CAT_TV,   V1_IR_NEC,     0x0004u, 0x09u, 19000u, 38000u },
    { "LG TV Vol +",    "LG",       V1_IR_CAT_TV,   V1_IR_NEC,     0x0004u, 0x02u, 19000u, 38000u },
    { "LG TV Vol -",    "LG",       V1_IR_CAT_TV,   V1_IR_NEC,     0x0004u, 0x03u, 19000u, 38000u },
    { "LG TV Input",    "LG",       V1_IR_CAT_TV,   V1_IR_NEC,     0x0004u, 0x0Bu, 19000u, 38000u },
    { "Samsung Power",  "Samsung",  V1_IR_CAT_TV,   V1_IR_NEC_EXT, 0x0707u, 0x02u, 19000u, 38000u },
    { "Samsung Mute",   "Samsung",  V1_IR_CAT_TV,   V1_IR_NEC_EXT, 0x0707u, 0x0Fu, 19000u, 38000u },
    { "Samsung Source", "Samsung",  V1_IR_CAT_TV,   V1_IR_NEC_EXT, 0x0707u, 0x01u, 19000u, 38000u },
    { "Sony TV Power",  "Sony",     V1_IR_CAT_TV,   V1_IR_SIRC12,  0x0001u, 0x15u, 20000u, 40000u },
    { "Sony TV Mute",   "Sony",     V1_IR_CAT_TV,   V1_IR_SIRC12,  0x0001u, 0x14u, 20000u, 40000u },
    { "Sony TV Input",  "Sony",     V1_IR_CAT_TV,   V1_IR_SIRC12,  0x0001u, 0x25u, 20000u, 40000u },
    { "TCL/Roku Power", "TCL/Roku", V1_IR_CAT_TV,   V1_IR_NEC_EXT, 0xC7EAu, 0x17u, 19000u, 38000u },
    { "Toshiba Power",  "Toshiba",  V1_IR_CAT_TV,   V1_IR_NEC,     0x0040u, 0x12u, 19000u, 38000u },
    { "Philips Power",  "Philips",  V1_IR_CAT_TV,   V1_IR_RC5,     0x0000u, 0x0Cu, 18000u, 36000u },
    /* Common Projector IR Hex Presets (10) */
    { "Epson Power",    "Epson",    V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0x5583u, 0x90u, 19000u, 38000u },
    { "Epson AV Mute",  "Epson",    V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0x5583u, 0x92u, 19000u, 38000u },
    { "Epson Source",   "Epson",    V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0x5583u, 0x91u, 19000u, 38000u },
    { "BenQ Power",     "BenQ",     V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0x3000u, 0x02u, 19000u, 38000u },
    { "BenQ Blank",     "BenQ",     V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0x3000u, 0x07u, 19000u, 38000u },
    { "BenQ Source",    "BenQ",     V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0x3000u, 0x04u, 19000u, 38000u },
    { "Optoma Power",   "Optoma",   V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0xCD32u, 0x02u, 19000u, 38000u },
    { "Optoma AV Mute", "Optoma",   V1_IR_CAT_PROJ, V1_IR_NEC_EXT, 0xCD32u, 0x0Bu, 19000u, 38000u },
    { "NEC Proj Power", "NEC Proj", V1_IR_CAT_PROJ, V1_IR_NEC,     0x0018u, 0x08u, 19000u, 38000u },
    { "Sony VPL Power", "Sony VPL", V1_IR_CAT_PROJ, V1_IR_SIRC12,  0x001Au, 0x15u, 20000u, 40000u },
};

int v1_ir_preset_count(void)
{
    return (int)(sizeof ir_presets / sizeof ir_presets[0]);
}

const v1_ir_preset_t *v1_ir_preset_get(int idx)
{
    int n = v1_ir_preset_count();
    if (idx < 0 || idx >= n)
        return NULL;
    return &ir_presets[idx];
}

const char *v1_ir_proto_name(v1_ir_proto_t proto)
{
    switch (proto) {
    case V1_IR_NEC:     return "NEC";
    case V1_IR_NEC_EXT: return "NEC16";
    case V1_IR_SIRC12:  return "SIRC12";
    case V1_IR_RC5:     return "RC5";
    default:            return "IR";
    }
}

const char *v1_ir_cat_name(v1_ir_cat_t cat)
{
    switch (cat) {
    case V1_IR_CAT_TV:   return "TV";
    case V1_IR_CAT_PROJ: return "Proj";
    default:             return "All";
    }
}

int v1_ir_preset_count_cat(v1_ir_cat_t cat)
{
    int total = v1_ir_preset_count();
    if (cat == V1_IR_CAT_ALL)
        return total;
    int count = 0;
    for (int i = 0; i < total; i++) {
        if (ir_presets[i].category == cat)
            count++;
    }
    return count;
}

int v1_ir_preset_index_in_cat(v1_ir_cat_t cat, int pos)
{
    if (pos < 0)
        return -1;
    int total = v1_ir_preset_count();
    if (cat == V1_IR_CAT_ALL)
        return pos < total ? pos : -1;
    int seen = 0;
    for (int i = 0; i < total; i++) {
        if (ir_presets[i].category == cat) {
            if (seen == pos)
                return i;
            seen++;
        }
    }
    return -1;
}

int v1_ir_is_power_preset(const v1_ir_preset_t *p)
{
    if (!p || !p->name)
        return 0;
    return strstr(p->name, "Power") != NULL;
}

int v1_ir_sweep_power_indices(v1_ir_cat_t cat, int *out_indices, int max_out)
{
    int total = v1_ir_preset_count();
    int n = 0;
    for (int i = 0; i < total; i++) {
        const v1_ir_preset_t *p = &ir_presets[i];
        if (cat != V1_IR_CAT_ALL && p->category != cat)
            continue;
        if (!v1_ir_is_power_preset(p))
            continue;
        if (out_indices && n < max_out)
            out_indices[n] = i;
        n++;
    }
    return n;
}

void v1_ir_custom_as_preset(const v1_ir_custom_t *c, v1_ir_preset_t *out)
{
    if (!c || !out)
        return;
    out->name = c->name;
    out->group = c->group;
    out->category = c->category;
    out->proto = c->proto;
    out->address = c->address;
    out->command = c->command;
    out->audio_hz = c->audio_hz;
    out->optical_hz = c->optical_hz;
}

static const char *skip_ws(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

static void trim_right(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = '\0';
}

static int parse_flipper_hex_bytes(const char *s, uint8_t out[4])
{
    memset(out, 0, 4);
    int n = 0;
    while (*s && n < 4) {
        s = skip_ws(s);
        if (!*s)
            break;
        char *end = NULL;
        unsigned long v = strtoul(s, &end, 16);
        if (end == s)
            break;
        out[n++] = (uint8_t)(v & 0xFFu);
        s = end;
    }
    return n;
}

static void flush_flipper_entry(int have_name, int is_parsed, int have_proto,
                                int have_addr, int have_cmd,
                                const char *name, v1_ir_proto_t proto,
                                const uint8_t addr_b[4], const uint8_t cmd_b[4],
                                v1_ir_custom_t *out, int max_out, int *count)
{
    if (!have_name || !is_parsed || !have_proto || !have_addr || !have_cmd)
        return;
    if (*count >= max_out)
        return;
    v1_ir_custom_t *dst = &out[*count];
    memset(dst, 0, sizeof *dst);
    snprintf(dst->name, sizeof dst->name, "%s", name);
    snprintf(dst->group, sizeof dst->group, "Card .ir");
    dst->category = (strstr(name, "Proj") || strstr(name, "proj")) ? V1_IR_CAT_PROJ : V1_IR_CAT_TV;
    dst->proto = proto;
    if (proto == V1_IR_NEC_EXT) {
        dst->address = (uint16_t)addr_b[0] | ((uint16_t)addr_b[1] << 8);
    } else {
        dst->address = (uint16_t)addr_b[0];
    }
    dst->command = cmd_b[0];
    if (proto == V1_IR_SIRC12) {
        dst->audio_hz = 20000u;
        dst->optical_hz = 40000u;
    } else if (proto == V1_IR_RC5) {
        dst->audio_hz = 18000u;
        dst->optical_hz = 36000u;
    } else {
        dst->audio_hz = 19000u;
        dst->optical_hz = 38000u;
    }
    (*count)++;
}

int v1_ir_parse_flipper(const char *text, v1_ir_custom_t *out, int max_out)
{
    if (!text || !out || max_out <= 0)
        return 0;
    int count = 0;
    int have_name = 0, is_parsed = 0, have_proto = 0, have_addr = 0, have_cmd = 0;
    char name[32] = "";
    v1_ir_proto_t proto = V1_IR_NEC;
    uint8_t addr_b[4] = {0}, cmd_b[4] = {0};

    const char *p = text;
    while (*p) {
        char line[160];
        size_t len = 0;
        while (*p && *p != '\n' && len + 1 < sizeof line)
            line[len++] = *p++;
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
            p++;
        line[len] = '\0';
        trim_right(line);
        const char *s = skip_ws(line);
        if (!*s || *s == '#')
            continue;

        if (strncmp(s, "name:", 5) == 0) {
            flush_flipper_entry(have_name, is_parsed, have_proto, have_addr, have_cmd,
                                name, proto, addr_b, cmd_b, out, max_out, &count);
            have_name = 1;
            is_parsed = 0;
            have_proto = 0;
            have_addr = 0;
            have_cmd = 0;
            snprintf(name, sizeof name, "%s", skip_ws(s + 5));
            for (char *c = name; *c; c++) {
                if (*c == '_')
                    *c = ' ';
            }
        } else if (strncmp(s, "type:", 5) == 0) {
            const char *v = skip_ws(s + 5);
            is_parsed = (strcmp(v, "parsed") == 0);
        } else if (strncmp(s, "protocol:", 9) == 0) {
            const char *v = skip_ws(s + 9);
            if (strcmp(v, "NEC") == 0) {
                proto = V1_IR_NEC;
                have_proto = 1;
            } else if (strcmp(v, "NECext") == 0 || strcmp(v, "NEC42ext") == 0) {
                proto = V1_IR_NEC_EXT;
                have_proto = 1;
            } else if (strncmp(v, "SIRC", 4) == 0) {
                proto = V1_IR_SIRC12;
                have_proto = 1;
            } else if (strncmp(v, "RC5", 3) == 0) {
                proto = V1_IR_RC5;
                have_proto = 1;
            } else {
                have_proto = 0;
            }
        } else if (strncmp(s, "address:", 8) == 0) {
            have_addr = parse_flipper_hex_bytes(s + 8, addr_b) > 0;
        } else if (strncmp(s, "command:", 8) == 0) {
            have_cmd = parse_flipper_hex_bytes(s + 8, cmd_b) > 0;
        }
    }
    flush_flipper_entry(have_name, is_parsed, have_proto, have_addr, have_cmd,
                        name, proto, addr_b, cmd_b, out, max_out, &count);
    return count;
}

int v1_ir_load_card_dir(const char *card_root, v1_ir_custom_t *out, int max_out)
{
    if (!card_root || !*card_root || !out || max_out <= 0)
        return 0;
    char dirpath[512];
    snprintf(dirpath, sizeof dirpath, "%s/ir", card_root);
    DIR *d = opendir(dirpath);
    if (!d)
        return 0;
    int total = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && total < max_out) {
        size_t n = strlen(de->d_name);
        if (n < 4 || strcmp(de->d_name + n - 3, ".ir") != 0)
            continue;
        char fpath[768];
        snprintf(fpath, sizeof fpath, "%s/%s", dirpath, de->d_name);
        FILE *f = fopen(fpath, "rb");
        if (!f)
            continue;
        char *buf = (char *)malloc(65536u);
        if (buf) {
            size_t rd = fread(buf, 1, 65535u, f);
            buf[rd] = '\0';
            int added = v1_ir_parse_flipper(buf, out + total, max_out - total);
            total += added;
            free(buf);
        }
        fclose(f);
    }
    closedir(d);
    return total;
}

static unsigned ir_us_to_frames(unsigned rate_hz, unsigned us)
{
    return (unsigned)(((uint64_t)rate_hz * (uint64_t)us + 500000ULL) / 1000000ULL);
}

unsigned v1_ir_nec_frames(unsigned rate_hz)
{
    if (rate_hz < 44100u)
        return 0;
    /* NEC frame: 9000us mark + 4500us space + 32 bits (max 2250us each) + 562us stop */
    return ir_us_to_frames(rate_hz, 9000u + 4500u + 32u * 2250u + 600u);
}

unsigned v1_ir_sirc12_frames(unsigned rate_hz)
{
    if (rate_hz < 44100u)
        return 0;
    /* 3 SIRC-12 frames spaced at 45ms period (~135ms total) */
    return ir_us_to_frames(rate_hz, 3u * 45000u);
}

unsigned v1_ir_rc5_frames(unsigned rate_hz)
{
    if (rate_hz < 44100u)
        return 0;
    /* 2 RC-5 frames (14 bits * 1778us = ~24.9ms each) + 89ms inter-frame gap (~140ms) */
    return ir_us_to_frames(rate_hz, 2u * 25000u + 90000u);
}

static unsigned ir_emit_mark_hz(int16_t *out, unsigned pos, unsigned cap,
                                unsigned count, unsigned rate_hz,
                                unsigned carrier_hz, double *phase)
{
    const double step = 2.0 * M_PI * (double)carrier_hz / (double)rate_hz;
    for (unsigned i = 0; i < count && pos < cap; i++, pos++) {
        int s = (int)lround(sin(*phase) * 30000.0);
        if (s > 32767) s = 32767;
        if (s < -32767) s = -32767;
        /* Anti-parallel dual-IR LED plug: L = +s, R = -s -> 2x drive & 2x optical freq */
        out[pos * 2]     = (int16_t)s;
        out[pos * 2 + 1] = (int16_t)(-s);
        *phase += step;
    }
    return pos;
}

static unsigned ir_emit_space(int16_t *out, unsigned pos, unsigned cap, unsigned count)
{
    for (unsigned i = 0; i < count && pos < cap; i++, pos++) {
        out[pos * 2] = 0;
        out[pos * 2 + 1] = 0;
    }
    return pos;
}

static unsigned ir_modulate_nec_word(uint32_t word, unsigned rate_hz,
                                     int16_t *stereo_out, unsigned cap_frames)
{
    if (!stereo_out || rate_hz < 44100u || cap_frames < v1_ir_nec_frames(rate_hz))
        return 0;

    double phase = 0.0;
    unsigned pos = 0;
    pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, ir_us_to_frames(rate_hz, 9000u),
                          rate_hz, 19000u, &phase);
    pos = ir_emit_space(stereo_out, pos, cap_frames, ir_us_to_frames(rate_hz, 4500u));
    unsigned bit_mark = ir_us_to_frames(rate_hz, 562u);
    unsigned sp0 = ir_us_to_frames(rate_hz, 562u);
    unsigned sp1 = ir_us_to_frames(rate_hz, 1687u);
    for (int b = 0; b < 32; b++) {
        pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, bit_mark, rate_hz, 19000u, &phase);
        pos = ir_emit_space(stereo_out, pos, cap_frames, ((word >> b) & 1u) ? sp1 : sp0);
    }
    pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, bit_mark, rate_hz, 19000u, &phase);
    return pos;
}

unsigned v1_ir_nec_modulate(uint8_t address, uint8_t command, unsigned rate_hz,
                            int16_t *stereo_out, unsigned cap_frames)
{
    uint32_t word = (uint32_t)address |
                    ((uint32_t)(uint8_t)(~address) << 8) |
                    ((uint32_t)command << 16) |
                    ((uint32_t)(uint8_t)(~command) << 24);
    return ir_modulate_nec_word(word, rate_hz, stereo_out, cap_frames);
}

unsigned v1_ir_nec_ext_modulate(uint16_t addr16, uint8_t command, unsigned rate_hz,
                                int16_t *stereo_out, unsigned cap_frames)
{
    uint32_t word = (uint32_t)(addr16 & 0xFFFFu) |
                    ((uint32_t)command << 16) |
                    ((uint32_t)(uint8_t)(~command) << 24);
    return ir_modulate_nec_word(word, rate_hz, stereo_out, cap_frames);
}

unsigned v1_ir_sirc12_modulate(uint8_t addr5, uint8_t cmd7, unsigned rate_hz,
                               int16_t *stereo_out, unsigned cap_frames)
{
    unsigned total = v1_ir_sirc12_frames(rate_hz);
    if (!stereo_out || total == 0 || cap_frames < total)
        return 0;

    uint16_t bits12 = (uint16_t)((cmd7 & 0x7Fu) | ((uint16_t)(addr5 & 0x1Fu) << 7));
    unsigned m_start = ir_us_to_frames(rate_hz, 2400u);
    unsigned m_one   = ir_us_to_frames(rate_hz, 1200u);
    unsigned m_zero  = ir_us_to_frames(rate_hz, 600u);
    unsigned sp      = ir_us_to_frames(rate_hz, 600u);
    unsigned period  = ir_us_to_frames(rate_hz, 45000u);

    unsigned pos = 0;
    double phase = 0.0;
    for (int rep = 0; rep < 3; rep++) {
        unsigned start_pos = pos;
        pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, m_start, rate_hz, 20000u, &phase);
        pos = ir_emit_space(stereo_out, pos, cap_frames, sp);
        for (int b = 0; b < 12; b++) {
            unsigned mk = ((bits12 >> b) & 1u) ? m_one : m_zero;
            pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, mk, rate_hz, 20000u, &phase);
            pos = ir_emit_space(stereo_out, pos, cap_frames, sp);
        }
        unsigned used = pos - start_pos;
        if (rep < 2 && period > used)
            pos = ir_emit_space(stereo_out, pos, cap_frames, period - used);
    }
    return pos;
}

unsigned v1_ir_rc5_modulate(uint8_t addr5, uint8_t cmd6, unsigned rate_hz,
                            int16_t *stereo_out, unsigned cap_frames)
{
    unsigned total = v1_ir_rc5_frames(rate_hz);
    if (!stereo_out || total == 0 || cap_frames < total)
        return 0;

    /* Philips RC-5 14-bit MSB-first frame: S1=1, S2=1, Toggle=0, 5-bit addr, 6-bit cmd.
     * Manchester bi-phase (889 us half-bit): bit 1 = space then mark; bit 0 = mark then space.
     * 18 kHz inverted stereo L/-R drives dual anti-parallel IR LEDs at 36 kHz optical rate. */
    uint16_t frame14 = (uint16_t)((1u << 13) | (1u << 12) |
                                  ((uint16_t)(addr5 & 0x1Fu) << 6) |
                                  (uint16_t)(cmd6 & 0x3Fu));
    unsigned half = ir_us_to_frames(rate_hz, 889u);
    unsigned gap  = ir_us_to_frames(rate_hz, 88900u);

    unsigned pos = 0;
    double phase = 0.0;
    for (int rep = 0; rep < 2; rep++) {
        for (int b = 13; b >= 0; b--) {
            if ((frame14 >> b) & 1u) {
                pos = ir_emit_space(stereo_out, pos, cap_frames, half);
                pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, half, rate_hz, 18000u, &phase);
            } else {
                pos = ir_emit_mark_hz(stereo_out, pos, cap_frames, half, rate_hz, 18000u, &phase);
                pos = ir_emit_space(stereo_out, pos, cap_frames, half);
            }
        }
        if (rep == 0)
            pos = ir_emit_space(stereo_out, pos, cap_frames, gap);
    }
    return pos;
}

unsigned v1_ir_preset_frames(const v1_ir_preset_t *p, unsigned rate_hz)
{
    if (!p)
        return 0;
    if (p->proto == V1_IR_SIRC12)
        return v1_ir_sirc12_frames(rate_hz);
    if (p->proto == V1_IR_RC5)
        return v1_ir_rc5_frames(rate_hz);
    return v1_ir_nec_frames(rate_hz);
}

unsigned v1_ir_modulate_preset(const v1_ir_preset_t *p, unsigned rate_hz,
                               int16_t *stereo_out, unsigned cap_frames)
{
    if (!p)
        return 0;
    switch (p->proto) {
    case V1_IR_NEC:
        return v1_ir_nec_modulate((uint8_t)(p->address & 0xFFu), p->command,
                                  rate_hz, stereo_out, cap_frames);
    case V1_IR_NEC_EXT:
        return v1_ir_nec_ext_modulate(p->address, p->command,
                                      rate_hz, stereo_out, cap_frames);
    case V1_IR_SIRC12:
        return v1_ir_sirc12_modulate((uint8_t)(p->address & 0x1Fu),
                                     (uint8_t)(p->command & 0x7Fu),
                                     rate_hz, stereo_out, cap_frames);
    case V1_IR_RC5:
        return v1_ir_rc5_modulate((uint8_t)(p->address & 0x1Fu),
                                  (uint8_t)(p->command & 0x3Fu),
                                  rate_hz, stereo_out, cap_frames);
    default:
        return 0;
    }
}

void v1_ir_burst_envelope(const v1_ir_preset_t *p, uint8_t *bars, unsigned n_bars)
{
    if (!bars || n_bars == 0)
        return;
    memset(bars, 0, n_bars);
    if (!p)
        return;
    if (p->proto == V1_IR_SIRC12) {
        uint16_t bits12 = (uint16_t)((p->command & 0x7Fu) | ((uint16_t)(p->address & 0x1Fu) << 7));
        for (unsigned i = 0; i < n_bars; i++) {
            if (i < 4) bars[i] = 100;
            else if (i == 4) bars[i] = 10;
            else {
                unsigned bit_idx = (i - 5) % 12;
                bars[i] = ((bits12 >> bit_idx) & 1u) ? 88 : 42;
            }
        }
        return;
    }
    if (p->proto == V1_IR_RC5) {
        uint16_t frame14 = (uint16_t)((1u << 13) | (1u << 12) |
                                      ((uint16_t)(p->address & 0x1Fu) << 6) |
                                      (uint16_t)(p->command & 0x3Fu));
        for (unsigned i = 0; i < n_bars; i++) {
            if (i >= 28u) {
                bars[i] = 10; /* inter-frame silence before repeat */
                continue;
            }
            unsigned bit_pos = 13u - (i / 2u);
            unsigned is_second = i & 1u;
            unsigned bit_val = (frame14 >> bit_pos) & 1u;
            unsigned mark = bit_val ? is_second : !is_second;
            bars[i] = mark ? (bit_pos >= 12u ? 100 : 86) : 14;
        }
        return;
    }
    uint32_t word = (p->proto == V1_IR_NEC_EXT)
        ? ((uint32_t)(p->address & 0xFFFFu) | ((uint32_t)p->command << 16) |
           ((uint32_t)(uint8_t)(~p->command) << 24))
        : ((uint32_t)(p->address & 0xFFu) | ((uint32_t)(uint8_t)(~(p->address & 0xFFu)) << 8) |
           ((uint32_t)p->command << 16) | ((uint32_t)(uint8_t)(~p->command) << 24));

    for (unsigned i = 0; i < n_bars; i++) {
        if (i < 4) {
            bars[i] = 100; /* 9.0 ms NEC leader mark */
        } else if (i < 6) {
            bars[i] = 8;   /* 4.5 ms NEC leader space */
        } else if (i + 1 == n_bars) {
            bars[i] = 75;  /* stop mark */
        } else {
            unsigned bit = ((i - 6) * 32u) / (n_bars - 7u);
            if (bit > 31u) bit = 31u;
            bars[i] = ((word >> bit) & 1u) ? 90 : 38;
        }
    }
}

/* ---- 4. Audio Lab Signal & Sweep Generator ---- */

void v1_siggen_init(v1_siggen_t *g, v1_sig_wave_t wave, unsigned rate_hz,
                    unsigned freq_hz, int amp)
{
    memset(g, 0, sizeof *g);
    g->wave = wave;
    g->rate_hz = rate_hz ? rate_hz : 48000u;
    g->freq_hz = freq_hz ? freq_hz : 1000u;
    if (amp < 0) amp = 0;
    if (amp > 32767) amp = 32767;
    g->amp = amp;
    g->invert_r = 0;
    g->sweep_start_hz = 20u;
    g->sweep_end_hz = 20000u;
    g->sweep_frames = g->rate_hz; /* 1.0 s default log sweep */
    g->sweep_pos = 0;
    g->rng = 0x9E3779B9u;
}

void v1_siggen_set_phase_invert(v1_siggen_t *g, int channel_mode)
{
    if (!g)
        return;
    if (channel_mode < 0 || channel_mode > 3)
        channel_mode = channel_mode ? 1 : 0;
    g->invert_r = channel_mode;
}

void v1_siggen_set_sweep(v1_siggen_t *g, unsigned f_start_hz, unsigned f_end_hz,
                         unsigned sweep_ms)
{
    if (!g)
        return;
    if (f_start_hz < 10u) f_start_hz = 10u;
    if (f_end_hz <= f_start_hz) f_end_hz = f_start_hz * 2u;
    if (f_end_hz > g->rate_hz / 2u) f_end_hz = g->rate_hz / 2u;
    if (sweep_ms < 2u) sweep_ms = 2u;
    g->sweep_start_hz = f_start_hz;
    g->sweep_end_hz = f_end_hz;
    g->sweep_frames = (unsigned)(((uint64_t)g->rate_hz * (uint64_t)sweep_ms) / 1000ULL);
    if (g->sweep_frames == 0)
        g->sweep_frames = g->rate_hz;
    g->sweep_pos = 0;
}

static double next_white(v1_siggen_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return ((double)(int32_t)x) / 2147483648.0;
}

void v1_siggen_fill(v1_siggen_t *g, int16_t *stereo_out, unsigned frames)
{
    if (!g || !stereo_out || frames == 0)
        return;
    const double inc = (double)g->freq_hz / (double)g->rate_hz;
    const double sweep_ratio = (g->sweep_start_hz > 0 && g->sweep_end_hz > g->sweep_start_hz)
        ? ((double)g->sweep_end_hz / (double)g->sweep_start_hz) : 1000.0;
    const double sweep_span = g->sweep_frames ? (double)g->sweep_frames : (double)g->rate_hz;

    for (unsigned i = 0; i < frames; i++) {
        double v = 0.0;
        if (g->wave == V1_SIG_SINE) {
            v = sin(g->phase * 2.0 * M_PI);
            g->phase += inc;
            if (g->phase >= 1.0)
                g->phase -= 1.0;
        } else if (g->wave == V1_SIG_SQUARE) {
            v = g->phase < (0.5 - 1e-12) ? 1.0 : -1.0;
            g->phase += inc;
            if (g->phase >= (1.0 - 1e-12)) {
                g->phase -= 1.0;
                if (g->phase < 0.0)
                    g->phase = 0.0;
            }
        } else if (g->wave == V1_SIG_SWEEP) {
            double frac = (double)g->sweep_pos / sweep_span;
            double inst_hz = (double)g->sweep_start_hz * pow(sweep_ratio, frac);
            v = sin(g->phase * 2.0 * M_PI);
            g->phase += inst_hz / (double)g->rate_hz;
            if (g->phase >= 1.0)
                g->phase -= floor(g->phase);
            g->sweep_pos++;
            if (g->sweep_pos >= g->sweep_frames)
                g->sweep_pos = 0;
        } else {
            double w = next_white(g);
            g->b0 = 0.99765 * g->b0 + w * 0.0990460;
            g->b1 = 0.96300 * g->b1 + w * 0.2965164;
            g->b2 = 0.57000 * g->b2 + w * 1.0526913;
            v = (g->b0 + g->b1 + g->b2 + w * 0.1848) * 0.22;
            if (v > 1.0) v = 1.0;
            if (v < -1.0) v = -1.0;
        }
        int s = (int)lround(v * (double)g->amp);
        if (s > 32767) s = 32767;
        if (s < -32767) s = -32767;
        int16_t l = (int16_t)s;
        int16_t r = (int16_t)s;
        if (g->invert_r == 1) {
            r = (int16_t)(-s);
        } else if (g->invert_r == 2) {
            r = 0; /* Left driver isolation */
        } else if (g->invert_r == 3) {
            l = 0; /* Right driver isolation */
        }
        stereo_out[i * 2] = l;
        stereo_out[i * 2 + 1] = r;
    }
}

/* ---- 5. Zero-Dependency QR Code Version 3-L (29x29, ISO/IEC 18004) ---- */

static uint8_t qr_gf_mul(uint8_t a, uint8_t b)
{
    uint8_t p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1u)
            p ^= a;
        uint8_t hi = (uint8_t)(a & 0x80u);
        a <<= 1;
        if (hi)
            a ^= 0x1Du; /* primitive poly x^8 + x^4 + x^3 + x^2 + 1 */
        b >>= 1;
    }
    return p;
}

static void qr_rs_ecc(const uint8_t *data, int data_len, uint8_t *ec, int ec_len)
{
    uint8_t gen[32];
    memset(gen, 0, sizeof gen);
    gen[0] = 1;
    uint8_t root = 1;
    for (int i = 0; i < ec_len; i++) {
        for (int j = i + 1; j >= 1; j--)
            gen[j] = (uint8_t)(gen[j] ^ qr_gf_mul(gen[j - 1], root));
        root = qr_gf_mul(root, 2);
    }
    memset(ec, 0, (size_t)ec_len);
    for (int i = 0; i < data_len; i++) {
        uint8_t factor = (uint8_t)(data[i] ^ ec[0]);
        memmove(ec, ec + 1, (size_t)(ec_len - 1));
        ec[ec_len - 1] = 0;
        for (int j = 0; j < ec_len; j++)
            ec[j] ^= qr_gf_mul(gen[j + 1], factor);
    }
}

static void qr_set_fn(uint8_t mod[V1_QR_SIZE * V1_QR_SIZE],
                      uint8_t is_fn[V1_QR_SIZE * V1_QR_SIZE],
                      int x, int y, uint8_t dark)
{
    if (x < 0 || y < 0 || x >= V1_QR_SIZE || y >= V1_QR_SIZE)
        return;
    mod[y * V1_QR_SIZE + x] = dark ? 1u : 0u;
    is_fn[y * V1_QR_SIZE + x] = 1u;
}

static void qr_draw_finder(uint8_t mod[V1_QR_SIZE * V1_QR_SIZE],
                           uint8_t is_fn[V1_QR_SIZE * V1_QR_SIZE],
                           int ox, int oy)
{
    for (int dy = -1; dy <= 7; dy++) {
        for (int dx = -1; dx <= 7; dx++) {
            int x = ox + dx, y = oy + dy;
            if (x < 0 || y < 0 || x >= V1_QR_SIZE || y >= V1_QR_SIZE)
                continue;
            int dark = 0;
            if (dx >= 0 && dx <= 6 && dy >= 0 && dy <= 6) {
                if (dx == 0 || dx == 6 || dy == 0 || dy == 6 ||
                    (dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4))
                    dark = 1;
            }
            qr_set_fn(mod, is_fn, x, y, (uint8_t)dark);
        }
    }
}

static void qr_draw_alignment(uint8_t mod[V1_QR_SIZE * V1_QR_SIZE],
                              uint8_t is_fn[V1_QR_SIZE * V1_QR_SIZE],
                              int cx, int cy)
{
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int dist = (dx < 0 ? -dx : dx);
            int dy_a = (dy < 0 ? -dy : dy);
            if (dy_a > dist) dist = dy_a;
            qr_set_fn(mod, is_fn, cx + dx, cy + dy, (dist == 0 || dist == 2) ? 1u : 0u);
        }
    }
}

static uint16_t qr_format_bits(uint16_t ec_bits, uint16_t mask_bits)
{
    uint16_t data = (uint16_t)((ec_bits << 3) | (mask_bits & 7u));
    uint16_t rem = (uint16_t)(data << 10);
    for (int i = 14; i >= 10; i--) {
        if ((rem >> i) & 1u)
            rem ^= (uint16_t)(0x537u << (i - 10));
    }
    return (uint16_t)(((data << 10) | rem) ^ 0x5412u);
}

int v1_qr_encode(const char *text, uint8_t out_modules[V1_QR_SIZE * V1_QR_SIZE])
{
    if (!text || !out_modules)
        return 0;
    size_t len = strlen(text);
    if (len == 0 || len > V1_QR_MAX_BYTES)
        return 0;

    /* Version 3-L: 55 data codewords + 15 RS ECC codewords = 70 codewords */
    uint8_t codewords[70];
    memset(codewords, 0, sizeof codewords);
    int bit_pos = 0;

    /* Helper macro to push MSB-first bits into codewords */
    #define QR_PUSH_BITS(val, nbits) do { \
        for (int _b = (nbits) - 1; _b >= 0; _b--) { \
            if (((val) >> _b) & 1u) \
                codewords[bit_pos >> 3] |= (uint8_t)(1u << (7 - (bit_pos & 7))); \
            bit_pos++; \
        } \
    } while (0)

    QR_PUSH_BITS(0x4u, 4);               /* Byte mode indicator */
    QR_PUSH_BITS((unsigned)len, 8);      /* Character count */
    for (size_t i = 0; i < len; i++)
        QR_PUSH_BITS((unsigned)(uint8_t)text[i], 8);
    int max_bits = 55 * 8;
    int term = max_bits - bit_pos;
    if (term > 4) term = 4;
    QR_PUSH_BITS(0u, term);
    while (bit_pos & 7)
        QR_PUSH_BITS(0u, 1);
    int pad_idx = 0;
    while (bit_pos < max_bits) {
        QR_PUSH_BITS((pad_idx & 1) ? 0x11u : 0xECu, 8);
        pad_idx++;
    }
    #undef QR_PUSH_BITS

    qr_rs_ecc(codewords, 55, codewords + 55, 15);

    uint8_t is_fn[V1_QR_SIZE * V1_QR_SIZE];
    memset(out_modules, 0, V1_QR_SIZE * V1_QR_SIZE);
    memset(is_fn, 0, sizeof is_fn);

    /* Finder patterns, alignment pattern (22,22), timing patterns, dark module */
    qr_draw_finder(out_modules, is_fn, 0, 0);
    qr_draw_finder(out_modules, is_fn, V1_QR_SIZE - 7, 0);
    qr_draw_finder(out_modules, is_fn, 0, V1_QR_SIZE - 7);
    qr_draw_alignment(out_modules, is_fn, 22, 22);
    for (int i = 8; i < V1_QR_SIZE - 8; i++) {
        qr_set_fn(out_modules, is_fn, i, 6, (i % 2 == 0) ? 1u : 0u);
        qr_set_fn(out_modules, is_fn, 6, i, (i % 2 == 0) ? 1u : 0u);
    }
    qr_set_fn(out_modules, is_fn, 8, V1_QR_SIZE - 8, 1u);

    /* Reserve format info cells (written with Mask 0 after data placement) */
    uint16_t fmt = qr_format_bits(0x01u, 0x00u); /* EC Level L = 01, Mask = 000 */
    static const int fmt_tl_x[15] = { 0,1,2,3,4,5,7,8, 8,8,8,8,8,8,8 };
    static const int fmt_tl_y[15] = { 8,8,8,8,8,8,8,8, 7,5,4,3,2,1,0 };
    for (int i = 0; i < 15; i++) {
        uint8_t b = (uint8_t)((fmt >> (14 - i)) & 1u);
        qr_set_fn(out_modules, is_fn, fmt_tl_x[i], fmt_tl_y[i], b);
        if (i < 7)
            qr_set_fn(out_modules, is_fn, 8, V1_QR_SIZE - 1 - i, b);
        else
            qr_set_fn(out_modules, is_fn, V1_QR_SIZE - 15 + i, 8, b);
    }

    /* Place 70 codewords (560 bits) in standard upward/downward 2-col zigzag + Mask 0 */
    int total_bits = 70 * 8;
    int bi = 0;
    int upward = 1;
    for (int right = V1_QR_SIZE - 1; right >= 1; right -= 2) {
        if (right == 6)
            right = 5;
        for (int step = 0; step < V1_QR_SIZE; step++) {
            int y = upward ? (V1_QR_SIZE - 1 - step) : step;
            for (int dx = 0; dx < 2; dx++) {
                int x = right - dx;
                if (is_fn[y * V1_QR_SIZE + x])
                    continue;
                uint8_t bit = 0;
                if (bi < total_bits) {
                    bit = (uint8_t)((codewords[bi >> 3] >> (7 - (bi & 7))) & 1u);
                    bi++;
                }
                if (((x + y) & 1) == 0) /* Mask 0: (row + col) % 2 == 0 */
                    bit ^= 1u;
                out_modules[y * V1_QR_SIZE + x] = bit;
            }
        }
        upward = !upward;
    }
    return V1_QR_SIZE;
}

/* ---- 6. MicroSD /card/vault.txt 2FA Vault Parser ---- */

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Copy src into dst, cut so that no UTF-8 letter is split at the end. */
static void utf8_copy(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0)
        return;
    size_t n = strlen(src);
    if (n > cap - 1)
        n = cap - 1;
    size_t j = n;
    while (j > 0 && n - j < 3 && ((unsigned char)src[j - 1] & 0xC0) == 0x80)
        j--;
    if (j > 0 && (unsigned char)src[j - 1] >= 0xC0) {
        unsigned char c = (unsigned char)src[j - 1];
        size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        if (n - (j - 1) < need)
            n = j - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void url_decode_copy(const char *src, size_t src_len, char *dst, size_t dst_cap)
{
    if (!dst || dst_cap == 0)
        return;
    size_t o = 0;
    for (size_t i = 0; i < src_len && o + 1 < dst_cap; i++) {
        if (src[i] == '%' && i + 2 < src_len) {
            int hi = hex_nibble(src[i + 1]);
            int lo = hex_nibble(src[i + 2]);
            if (hi >= 0 && lo >= 0) {
                unsigned char ch = (unsigned char)((hi << 4) | lo);
                dst[o++] = (ch < 0x20 || ch == 0x7F) ? ' ' : (char)ch;   /* UTF-8 bytes kept */
                i += 2;
                continue;
            }
        }
        if (src[i] == '+')
            dst[o++] = ' ';
        else
            dst[o++] = src[i];
    }
    dst[o] = '\0';
    trim_right(dst);
}

static void vault_clean_secret(const char *src, char *dst, size_t dst_cap)
{
    size_t o = 0;
    for (const char *p = src; *p && o + 1 < dst_cap; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '-' || c == '\t')
            continue;
        if (c >= 'a' && c <= 'z')
            c = (unsigned char)(c - 'a' + 'A');
        dst[o++] = (char)c;
    }
    dst[o] = '\0';
}

static void vault_default_qr_payload(const char *label, const char *b32_secret,
                                     char *out, size_t out_cap)
{
    if (!out || out_cap == 0)
        return;
    /* Build compact URI-safe label (no spaces) for otpauth://totp/<lbl>?secret=<sec> */
    char clean[24];
    size_t cl = 0;
    for (const char *p = label; *p && cl + 1 < sizeof clean; p++) {
        unsigned char c = (unsigned char)*p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == ':' || c == '-' || c == '_' || c == '.')
            clean[cl++] = (char)c;
    }
    clean[cl] = '\0';
    if (cl == 0)
        snprintf(clean, sizeof clean, "V1");

    char uri[96];
    int n = snprintf(uri, sizeof uri, "otpauth://totp/%s?secret=%s", clean, b32_secret);
    if (n > 0 && n <= V1_QR_MAX_BYTES) {
        snprintf(out, out_cap, "%s", uri);
        return;
    }
    n = snprintf(uri, sizeof uri, "otpauth://totp/V1?secret=%s", b32_secret);
    if (n > 0 && n <= V1_QR_MAX_BYTES) {
        snprintf(out, out_cap, "%s", uri);
        return;
    }
    snprintf(out, out_cap, "%.*s", V1_QR_MAX_BYTES, b32_secret);
}

static int vault_parse_otpauth(const char *s, v1_vault_entry_t *e)
{
    /* otpauth://totp/<label>?secret=<b32>[&issuer=<iss>] */
    const char *prefix = "otpauth://totp/";
    size_t plen = strlen(prefix);
    if (strncmp(s, prefix, plen) != 0)
        return 0;
    const char *rest = s + plen;
    const char *q = strchr(rest, '?');
    if (!q || q == rest)
        return 0;

    char raw_label[64];
    url_decode_copy(rest, (size_t)(q - rest), raw_label, sizeof raw_label);

    char secret_raw[96] = "";
    char issuer_raw[48] = "";
    const char *p = q + 1;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t kv_len = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', kv_len);
        if (eq) {
            size_t klen = (size_t)(eq - p);
            const char *val = eq + 1;
            size_t vlen = kv_len - klen - 1;
            if (klen == 6 && strncmp(p, "secret", 6) == 0)
                url_decode_copy(val, vlen, secret_raw, sizeof secret_raw);
            else if (klen == 6 && strncmp(p, "issuer", 6) == 0)
                url_decode_copy(val, vlen, issuer_raw, sizeof issuer_raw);
        }
        if (!amp)
            break;
        p = amp + 1;
    }

    char clean_sec[64];
    vault_clean_secret(secret_raw, clean_sec, sizeof clean_sec);
    uint8_t dec[40];
    if (v1_base32_decode(clean_sec, dec, sizeof dec) <= 0)
        return 0;

    memset(e, 0, sizeof *e);
    utf8_copy(e->label, sizeof e->label, *raw_label ? raw_label : "Account");
    utf8_copy(e->issuer, sizeof e->issuer, *issuer_raw ? issuer_raw : "A new code every 30 s");
    snprintf(e->b32_secret, sizeof e->b32_secret, "%s", clean_sec);
    snprintf(e->qr_title, sizeof e->qr_title, "To add it to a phone");
    if (strlen(s) <= V1_QR_MAX_BYTES)
        snprintf(e->qr_payload, sizeof e->qr_payload, "%s", s);
    else
        vault_default_qr_payload(e->label, e->b32_secret, e->qr_payload, sizeof e->qr_payload);
    return 1;
}

int v1_vault_parse(const char *text, v1_vault_entry_t *out, int max_out)
{
    if (!text || !out || max_out <= 0)
        return 0;
    int count = 0;
    const char *p = text;
    while (*p && count < max_out) {
        char line[256];
        size_t len = 0;
        while (*p && *p != '\n' && len + 1 < sizeof line)
            line[len++] = *p++;
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
            p++;
        line[len] = '\0';
        trim_right(line);
        const char *s = skip_ws(line);
        if (!*s || *s == '#')
            continue;

        v1_vault_entry_t e;
        if (strncmp(s, "otpauth://totp/", 15) == 0) {
            if (vault_parse_otpauth(s, &e))
                out[count++] = e;
            continue;
        }

        /* Split on '|' if present, otherwise '\t' */
        char sep = strchr(s, '|') ? '|' : '\t';
        const char *fields[5] = {NULL, NULL, NULL, NULL, NULL};
        char work[256];
        snprintf(work, sizeof work, "%s", s);
        int nf = 0;
        char *cur = work;
        while (nf < 5) {
            char *next = strchr(cur, sep);
            if (next)
                *next = '\0';
            trim_right(cur);
            fields[nf++] = skip_ws(cur);
            if (!next)
                break;
            cur = next + 1;
        }
        if (nf < 2 || !*fields[0] || !*fields[1])
            continue;

        char clean_sec[64];
        vault_clean_secret(fields[1], clean_sec, sizeof clean_sec);
        uint8_t dec[40];
        if (v1_base32_decode(clean_sec, dec, sizeof dec) <= 0)
            continue;

        memset(&e, 0, sizeof e);
        utf8_copy(e.label, sizeof e.label, fields[0]);
        snprintf(e.b32_secret, sizeof e.b32_secret, "%s", clean_sec);
        utf8_copy(e.issuer, sizeof e.issuer, (nf >= 3 && *fields[2]) ? fields[2] : "A new code every 30 s");
        if (nf >= 4 && *fields[3]) {
            snprintf(e.qr_payload, sizeof e.qr_payload, "%s", fields[3]);
            snprintf(e.qr_title, sizeof e.qr_title, "%s",
                     (nf >= 5 && *fields[4]) ? fields[4] : e.label);
        } else {
            snprintf(e.qr_title, sizeof e.qr_title, "%s",
                     (nf >= 5 && *fields[4]) ? fields[4] : "To add it to a phone");
            vault_default_qr_payload(e.label, e.b32_secret, e.qr_payload, sizeof e.qr_payload);
        }
        out[count++] = e;
    }
    return count;
}

int v1_vault_load_card(const char *card_root, v1_vault_entry_t *out, int max_out)
{
    if (!card_root || !*card_root || !out || max_out <= 0)
        return -1;
    char fpath[768];
    snprintf(fpath, sizeof fpath, "%s/vault.txt", card_root);
    FILE *f = fopen(fpath, "rb");
    if (!f)
        return -1;
    char *buf = (char *)malloc(65536u);
    if (!buf) {
        fclose(f);
        return -1;
    }
    size_t rd = fread(buf, 1, 65535u, f);
    buf[rd] = '\0';
    fclose(f);
    int n = v1_vault_parse(buf, out, max_out);
    free(buf);
    return n;
}

/* ---- 7. Read-Only Rescue ISO / .img Scanner (/card/iso/) ---- */

int v1_iso_validate_name(const char *name)
{
    if (!name || !name[0])
        return 0;
    size_t len = strlen(name);
    if (len < 5u || len >= 64u)
        return 0;
    if (name[0] == '.' || name[0] == '-')
        return 0;
    if (strstr(name, "..") != NULL)
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok)
            return 0;
    }
    const char *ext = name + len - 4;
    if ((ext[0] == '.') &&
        ((tolower((unsigned char)ext[1]) == 'i' &&
          tolower((unsigned char)ext[2]) == 's' &&
          tolower((unsigned char)ext[3]) == 'o') ||
         (tolower((unsigned char)ext[1]) == 'i' &&
          tolower((unsigned char)ext[2]) == 'm' &&
          tolower((unsigned char)ext[3]) == 'g')))
        return 1;
    return 0;
}

static int cmp_iso_entry(const void *a, const void *b)
{
    const v1_iso_entry_t *ea = (const v1_iso_entry_t *)a;
    const v1_iso_entry_t *eb = (const v1_iso_entry_t *)b;
    return strcmp(ea->name, eb->name);
}

int v1_iso_scan_dir(const char *card_root, v1_iso_entry_t *out, int max_out)
{
    if (!card_root || !card_root[0] || !out || max_out <= 0)
        return 0;
    char dirpath[512];
    int dn = snprintf(dirpath, sizeof dirpath, "%s/iso", card_root);
    if (dn <= 0 || (size_t)dn >= sizeof dirpath)
        return 0;

    DIR *d = opendir(dirpath);
    if (!d)
        return 0;

    int count = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && count < max_out) {
        if (!v1_iso_validate_name(de->d_name))
            continue;
        char fpath[256];
        int fn = snprintf(fpath, sizeof fpath, "%s/%s", dirpath, de->d_name);
        if (fn <= 0 || (size_t)fn >= sizeof fpath)
            continue;
        struct stat st;
        if (lstat(fpath, &st) != 0 || !S_ISREG(st.st_mode))
            continue;

        v1_iso_entry_t *e = &out[count];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%.63s", de->d_name);
        snprintf(e->path, sizeof e->path, "%s", fpath);
        e->size_bytes = st.st_size > 0 ? (uint64_t)st.st_size : 0ULL;
        size_t nlen = strlen(de->d_name);
        e->is_iso = (nlen >= 4 && tolower((unsigned char)de->d_name[nlen - 1]) == 'o') ? 1 : 0;
        count++;
    }
    closedir(d);

    if (count > 1)
        qsort(out, (size_t)count, sizeof out[0], cmp_iso_entry);
    return count;
}
