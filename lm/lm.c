#include "lm.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "lm reads its little-endian file in place"
#endif

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#define HDR_BYTES 128u
#define CRC_OFF 124u
#define TOK_BYTES 8u                    /* length byte, text, NULs */
#define MAX_FILE (512u << 20)
#define MAX_STATE (256u << 20)          /* everything but the weights */

typedef struct {
    int rows, cols;
    const float *f;                     /* LM_F32 */
    const float *scale;                 /* LM_Q8: one per row */
    const int8_t *q;
} mat;

typedef struct {
    const float *norm1, *norm2;
    mat qkv, out, gate, up, down;
} layer;

struct lm {
    lm_info in;
    float eps;
    int pos;
    const uint8_t *tok;                 /* vocab * TOK_BYTES */
    const uint8_t *map;                 /* LM_MMAP: munmap this */
    size_t map_len;
    mat emb;
    const float *final_norm;
    layer *layers;
    float *kv;                          /* layer, position, K then V, d_model */
    float *rope;                        /* position, head_dim/2, (cos, sin) */
    float *x, *h, *t, *qkv, *gate, *up, *att, *logits;
    int16_t *xq;
    int16_t ascii[128];
};

/* ---- file ------------------------------------------------------------- */

typedef struct {
    uint32_t dtype, vocab, ctx, d, layers, heads, ff;
    float theta, eps;
    uint32_t sp[6];                     /* pad bos user sep eos unk */
    uint32_t crc;
    uint64_t file_bytes;
} header;

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static float rdf(const uint8_t *p)
{
    float v;
    memcpy(&v, p, 4);
    return v;
}

static uint64_t mat_bytes(uint32_t dtype, uint64_t rows, uint64_t cols)
{
    if (dtype == LM_F32)
        return rows * cols * 4;
    return rows * 4 + ((rows * cols + 3) & ~(uint64_t)3);
}

/* Checks every field; the limits keep all later products within range. */
static int parse_header(const uint8_t *b, uint64_t len, header *h)
{
    int i, j;
    uint64_t want;

    if (len < HDR_BYTES || memcmp(b, "V1LM", 4) != 0 || rd32(b + 4) != 1 ||
        rd32(b + 8) != HDR_BYTES)
        return LM_EFORMAT;
    h->dtype = rd32(b + 12);
    h->vocab = rd32(b + 16);
    h->ctx = rd32(b + 20);
    h->d = rd32(b + 24);
    h->layers = rd32(b + 28);
    h->heads = rd32(b + 32);
    h->ff = rd32(b + 36);
    h->theta = rdf(b + 40);
    h->eps = rdf(b + 44);
    for (i = 0; i < 6; i++)
        h->sp[i] = rd32(b + 48 + 4 * i);
    h->crc = rd32(b + CRC_OFF);
    for (i = 80; i < (int)CRC_OFF; i++)
        if (b[i])
            return LM_EFORMAT;          /* reserved */

    if (h->dtype > LM_Q8 || h->vocab < 7 || h->vocab > 4096 ||
        h->ctx < 2 || h->ctx > 4096 || h->d < 2 || h->d > 4096 ||
        h->layers < 1 || h->layers > 64 || h->heads < 1 || h->heads > 64 ||
        h->ff < 1 || h->ff > 16384)
        return LM_EFORMAT;
    if (h->d % h->heads || (h->d / h->heads) % 2)
        return LM_EFORMAT;
    if (!(h->theta >= 1.0f && h->theta <= 1e9f) ||
        !(h->eps >= 0.0f && h->eps <= 1.0f))
        return LM_EFORMAT;              /* also NaN */
    for (i = 0; i < 6; i++) {
        if (h->sp[i] >= h->vocab)
            return LM_EFORMAT;
        for (j = 0; j < i; j++)
            if (h->sp[i] == h->sp[j])
                return LM_EFORMAT;
    }

    want = mat_bytes(h->dtype, 3 * h->d, h->d)
         + mat_bytes(h->dtype, h->d, h->d)
         + 2 * mat_bytes(h->dtype, h->ff, h->d)
         + mat_bytes(h->dtype, h->d, h->ff)
         + 2 * 4 * (uint64_t)h->d;
    want = want * h->layers + mat_bytes(h->dtype, h->vocab, h->d) +
           4 * (uint64_t)h->d + (uint64_t)TOK_BYTES * h->vocab + HDR_BYTES;
    h->file_bytes = want;
    if (rd32(b + 72) != (uint32_t)want || rd32(b + 76) != (uint32_t)(want >> 32) ||
        want != len || want > MAX_FILE)
        return LM_ESIZE;
    return LM_OK;
}

/* CRC-32 as zlib's; the table lives on the stack, there is no global state. */
static uint32_t file_crc(const uint8_t *b, size_t len)
{
    uint32_t t[256], c, i, k;
    size_t n;

    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        t[i] = c;
    }
    c = 0xFFFFFFFFu;
    for (n = 0; n < CRC_OFF; n++)
        c = t[(c ^ b[n]) & 255] ^ (c >> 8);
    for (n = HDR_BYTES; n < len; n++)
        c = t[(c ^ b[n]) & 255] ^ (c >> 8);
    return ~c;
}

/* ---- set-up ----------------------------------------------------------- */

/* Hands out 16-byte aligned pieces; with base NULL it only counts. */
typedef struct {
    uint8_t *base;
    uint64_t used;
} arena;

static void *take(arena *a, uint64_t bytes)
{
    void *p = a->base ? a->base + a->used : NULL;
    a->used += (bytes + 15) & ~(uint64_t)15;
    return p;
}

static void take_state(arena *a, const header *h, lm_t *m)
{
    uint64_t f = sizeof(float), d = h->d, big = h->ff > d ? h->ff : d;
    lm_t dummy;

    if (!m)
        m = &dummy;
    m->layers = take(a, (uint64_t)h->layers * sizeof(layer));
    m->x = take(a, d * f);
    m->h = take(a, d * f);
    m->t = take(a, d * f);
    m->qkv = take(a, 3 * d * f);
    m->gate = take(a, h->ff * f);
    m->up = take(a, h->ff * f);
    m->att = take(a, h->ctx * f);
    m->logits = take(a, h->vocab * f);
    m->xq = take(a, big * sizeof(int16_t));
    m->rope = take(a, h->ctx * (d / h->heads) * f);
    m->kv = take(a, (uint64_t)h->layers * h->ctx * 2 * d * f);
}

static const uint8_t *get_mat(mat *m, uint32_t dtype, const uint8_t *p,
                              uint32_t rows, uint32_t cols)
{
    memset(m, 0, sizeof *m);
    m->rows = (int)rows;
    m->cols = (int)cols;
    if (dtype == LM_F32) {
        m->f = (const float *)(const void *)p;
    } else {
        m->scale = (const float *)(const void *)p;
        m->q = (const int8_t *)(p + 4 * (size_t)rows);
    }
    return p + mat_bytes(dtype, rows, cols);
}

static int set_up(lm_t *m, const header *h, const uint8_t *file)
{
    const uint8_t *p = file + HDR_BYTES;
    uint32_t i, j, d = h->d, hd = h->d / h->heads;

    if (file_crc(file, (size_t)h->file_bytes) != h->crc)
        return LM_ECRC;

    m->in.dtype = (int)h->dtype;
    m->in.vocab = (int)h->vocab;
    m->in.ctx = (int)h->ctx;
    m->in.d_model = (int)d;
    m->in.n_layers = (int)h->layers;
    m->in.n_heads = (int)h->heads;
    m->in.d_ff = (int)h->ff;
    m->in.bos = (int)h->sp[1];
    m->in.user = (int)h->sp[2];
    m->in.sep = (int)h->sp[3];
    m->in.eos = (int)h->sp[4];
    m->in.unk = (int)h->sp[5];
    m->in.file_bytes = (size_t)h->file_bytes;
    m->eps = h->eps;

    m->tok = p;
    for (i = 0; i < 128; i++)
        m->ascii[i] = (int16_t)h->sp[5];
    for (i = 0; i < h->vocab; i++, p += TOK_BYTES) {
        if (p[0] < 1 || p[0] > TOK_BYTES - 2)
            return LM_EFORMAT;
        for (j = 1; j < TOK_BYTES; j++)
            if ((p[j] != 0) != (j <= p[0]))
                return LM_EFORMAT;
        if (p[0] == 1 && p[1] < 128)
            m->ascii[p[1]] = (int16_t)i;
    }

    p = get_mat(&m->emb, h->dtype, p, h->vocab, d);
    for (i = 0; i < h->layers; i++) {
        layer *l = &m->layers[i];
        l->norm1 = (const float *)(const void *)p;
        p += 4 * (size_t)d;
        p = get_mat(&l->qkv, h->dtype, p, 3 * d, d);
        p = get_mat(&l->out, h->dtype, p, d, d);
        l->norm2 = (const float *)(const void *)p;
        p += 4 * (size_t)d;
        p = get_mat(&l->gate, h->dtype, p, h->ff, d);
        p = get_mat(&l->up, h->dtype, p, h->ff, d);
        p = get_mat(&l->down, h->dtype, p, d, h->ff);
    }
    m->final_norm = (const float *)(const void *)p;

    for (j = 0; j < hd / 2; j++) {
        float freq = 1.0f / powf(h->theta, (float)(2 * j) / (float)hd);
        for (i = 0; i < h->ctx; i++) {
            float a = (float)i * freq;
            m->rope[i * hd + 2 * j] = cosf(a);
            m->rope[i * hd + 2 * j + 1] = sinf(a);
        }
    }
    return LM_OK;
}

/* One malloc for the struct, the state and (copy_file) the weights. */
static lm_t *new_model(const header *h, int copy_file, uint8_t **file, int *err)
{
    arena a = { NULL, 0 };
    uint64_t state;
    uint8_t *mem;
    lm_t *m;

    take(&a, sizeof(lm_t));
    take_state(&a, h, NULL);
    state = a.used;
    if (copy_file)
        take(&a, h->file_bytes);
    if (state > MAX_STATE || a.used + 16 > (size_t)-1 ||
        !(mem = malloc((size_t)a.used))) {
        *err = LM_ENOMEM;
        return NULL;
    }
    m = (lm_t *)(void *)mem;
    memset(m, 0, sizeof *m);
    m->in.alloc_bytes = (size_t)a.used;
    a.base = mem;
    a.used = 0;
    take(&a, sizeof(lm_t));
    take_state(&a, h, m);
    if (copy_file)
        *file = take(&a, h->file_bytes);
    return m;
}

static int read_all(int fd, uint8_t *p, size_t n)
{
    while (n) {
        ssize_t r = read(fd, p, n);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

lm_t *lm_open(const char *path, unsigned flags, int *err)
{
    int dummy, fd;
    uint8_t hb[HDR_BYTES], *file = NULL;
    void *map = MAP_FAILED;
    struct stat st;
    header h;
    lm_t *m = NULL;

    if (!err)
        err = &dummy;
    if (!path || (flags & ~LM_MMAP)) {
        *err = LM_EARG;
        return NULL;
    }
    *err = LM_EIO;
    fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);  /* no hang on a FIFO */
    if (fd < 0)
        return NULL;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
        goto done;
    if (st.st_size < (off_t)HDR_BYTES) {
        *err = LM_EFORMAT;
        goto done;
    }
    if (read_all(fd, hb, sizeof hb) != 0)
        goto done;
    if ((*err = parse_header(hb, (uint64_t)st.st_size, &h)) != LM_OK)
        goto done;

    if (!(m = new_model(&h, !(flags & LM_MMAP), &file, err)))
        goto done;
    if (flags & LM_MMAP) {
        map = mmap(NULL, (size_t)h.file_bytes, PROT_READ, MAP_PRIVATE, fd, 0);
        file = map == MAP_FAILED ? NULL : map;
    } else {
        memcpy(file, hb, sizeof hb);
        if (read_all(fd, file + HDR_BYTES, (size_t)h.file_bytes - HDR_BYTES))
            file = NULL;
    }
    /* A mapped header could have changed since it was checked: the CRC covers
     * it, and only the checked copy in h is ever used. */
    *err = file ? set_up(m, &h, file) : LM_EIO;
    if (*err != LM_OK) {
        if (map != MAP_FAILED)
            munmap(map, (size_t)h.file_bytes);
        free(m);
        m = NULL;
    } else if (map != MAP_FAILED) {
        m->map = map;
        m->map_len = (size_t)h.file_bytes;
    }
done:
    close(fd);
    return m;
}

lm_t *lm_open_mem(const void *data, size_t len, int *err)
{
    int dummy;
    uint8_t *file = NULL;
    header h;
    lm_t *m;

    if (!err)
        err = &dummy;
    if (!data) {
        *err = LM_EARG;
        return NULL;
    }
    if ((*err = parse_header(data, len, &h)) != LM_OK)
        return NULL;
    if (!(m = new_model(&h, 1, &file, err)))
        return NULL;
    memcpy(file, data, len);
    if ((*err = set_up(m, &h, file)) != LM_OK) {
        free(m);
        return NULL;
    }
    return m;
}

void lm_close(lm_t *m)
{
    if (!m)
        return;
    if (m->map)
        munmap((void *)(uintptr_t)m->map, m->map_len);
    free(m);
}

const char *lm_strerror(int err)
{
    switch (err) {
    case LM_OK: return "ok";
    case LM_EIO: return "cannot read the file";
    case LM_EFORMAT: return "not a valid model file";
    case LM_ESIZE: return "file size does not match its header";
    case LM_ECRC: return "checksum mismatch, the file is damaged";
    case LM_ENOMEM: return "not enough memory";
    case LM_EARG: return "bad argument";
    }
    return "unknown error";
}

void lm_get_info(const lm_t *m, lm_info *out)
{
    *out = m->in;
}

/* ---- tokenizer -------------------------------------------------------- */

/* Length of the valid UTF-8 character at s, or 0. */
static int utf8_len(const uint8_t *s)
{
    int n, i;
    uint32_t c;

    if (s[0] < 0x80)
        return 1;
    if (s[0] >= 0xC2 && s[0] <= 0xDF)
        n = 2, c = s[0] & 0x1F;
    else if ((s[0] & 0xF0) == 0xE0)
        n = 3, c = s[0] & 0x0F;
    else if (s[0] >= 0xF0 && s[0] <= 0xF4)
        n = 4, c = s[0] & 0x07;
    else
        return 0;
    for (i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80)      /* also stops at the NUL */
            return 0;
        c = c << 6 | (s[i] & 0x3F);
    }
    if ((n == 3 && c < 0x800) || (n == 4 && c < 0x10000) || c > 0x10FFFF ||
        (c >= 0xD800 && c <= 0xDFFF))
        return 0;
    return n;
}

int lm_encode(const lm_t *m, const char *text, int *ids, int cap)
{
    const uint8_t *s = (const uint8_t *)text;
    int n = 0;

    while (*s && n < 0x7FFFFFFF) {
        int id = m->in.unk, len = utf8_len(s), i;
        if (len == 1) {
            id = m->ascii[*s];
        } else if (len > 1) {
            for (i = 0; i < m->in.vocab; i++) {
                const uint8_t *t = m->tok + (size_t)i * TOK_BYTES;
                if (t[0] == len && memcmp(t + 1, s, (size_t)len) == 0) {
                    id = i;
                    break;
                }
            }
        }
        if (n < cap)
            ids[n] = id;
        n++;
        s += len ? len : 1;
    }
    return n;
}

int lm_encode_prompt(const lm_t *m, const char *text, int *ids, int cap)
{
    int max = m->in.ctx - 1, n;

    if (!text || !ids || cap < max)
        return LM_EARG;
    ids[0] = m->in.bos;
    if (max < 2)
        return 1;
    ids[1] = m->in.user;
    n = lm_encode(m, text, ids + 2, max - 2);
    if (n >= max - 2)
        return max;                     /* full: no room for <sep> */
    ids[2 + n] = m->in.sep;
    return n + 3;
}

const char *lm_piece(const lm_t *m, int id)
{
    if (id < 0 || id >= m->in.vocab)
        return "";
    return (const char *)m->tok + (size_t)id * TOK_BYTES + 1;
}

/* ---- arithmetic ------------------------------------------------------- */

/* e^x to about 1 ulp. Own copy because glibc 2.22's expf saves and restores
 * the FPU mode on each call, and because its libm is built with madd.s, which
 * some XBurst cores get wrong (README.md). */
static float fexp(float x)
{
    union { float f; int32_t i; } u;
    float r, p;
    int n;

    if (!(x > -87.0f))
        return 0.0f;                    /* also NaN */
    if (x > 88.0f)
        x = 88.0f;
    n = (int)(x * 1.44269504f + (x < 0 ? -0.5f : 0.5f));
    r = x - (float)n * 0.693359375f;
    r = r + (float)n * 2.12194440e-4f;
    p = 1.0f / 720;
    p = p * r + 1.0f / 120;
    p = p * r + 1.0f / 24;
    p = p * r + 1.0f / 6;
    p = p * r + 0.5f;
    p = p * r + 1.0f;
    p = p * r + 1.0f;
    u.i = (n + 127) << 23;
    return p * u.f;
}

/* Four rows at a time: x[j] is loaded once and the four sums are independent,
 * so an add never waits for the one before it. */
static void matvec_f32(const mat *m, const float *x, float *y)
{
    int r, j, n = m->cols;
    const float *a = m->f;

    for (r = 0; r + 4 <= m->rows; r += 4, a += 4 * (size_t)n) {
        const float *b = a + n, *c = b + n, *d = c + n;
        float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        for (j = 0; j < n; j++) {
            float v = x[j];
            s0 += a[j] * v;
            s1 += b[j] * v;
            s2 += c[j] * v;
            s3 += d[j] * v;
        }
        y[r] = s0;
        y[r + 1] = s1;
        y[r + 2] = s2;
        y[r + 3] = s3;
    }
    for (; r < m->rows; r++, a += n) {
        float s = 0;
        for (j = 0; j < n; j++)
            s += a[j] * x[j];
        y[r] = s;
    }
}

/* Largest input value whose sums over cols products fit in 31 bits. */
static int q_limit(int cols)
{
    int q = 0x7FFFFFFF / 128 / cols;
    return q > 32767 ? 32767 : q;
}

/* int8 weights times the input rounded to integers of up to 16 bits: the
 * products are as cheap as with an 8-bit input and lose far less. */
static void matvec_q8(const mat *m, const float *x, int16_t *xq, float *y)
{
    int r, j, n = m->cols, lim = q_limit(n);
    float max = 0, k, back, flim = (float)lim;
    const int8_t *a = m->q;

    for (j = 0; j < n; j++) {
        float v = fabsf(x[j]);
        if (v > max)
            max = v;
    }
    if (!(max > 1e-30f)) {
        memset(y, 0, (size_t)m->rows * sizeof *y);
        return;
    }
    k = flim / max;
    back = max / flim;
    for (j = 0; j < n; j++) {
        float v = x[j] * k;
        v += v < 0 ? -0.5f : 0.5f;
        if (!(v > -flim))               /* also NaN: the sums stay in range */
            v = -flim;
        else if (v > flim)
            v = flim;
        xq[j] = (int16_t)v;
    }
    for (r = 0; r < m->rows; r++, a += n) {
        int32_t s = 0;
        for (j = 0; j + 8 <= n; j += 8) {
            s += a[j] * xq[j];
            s += a[j + 1] * xq[j + 1];
            s += a[j + 2] * xq[j + 2];
            s += a[j + 3] * xq[j + 3];
            s += a[j + 4] * xq[j + 4];
            s += a[j + 5] * xq[j + 5];
            s += a[j + 6] * xq[j + 6];
            s += a[j + 7] * xq[j + 7];
        }
        for (; j < n; j++)
            s += a[j] * xq[j];
        y[r] = (float)s * (m->scale[r] * back);
    }
}

static void matvec(lm_t *m, const mat *a, const float *x, float *y)
{
    if (a->f)
        matvec_f32(a, x, y);
    else
        matvec_q8(a, x, m->xq, y);
}

static void rmsnorm(const float *x, const float *w, float eps, int n, float *y)
{
    float s = 0, k;
    int i;

    for (i = 0; i < n; i++)
        s += x[i] * x[i];
    k = 1.0f / sqrtf(s / (float)n + eps);
    for (i = 0; i < n; i++)
        y[i] = x[i] * k * w[i];
}

static void rotate(float *v, const float *rope, int hd)
{
    int i;
    for (i = 0; i < hd; i += 2) {
        float a = v[i], b = v[i + 1], c = rope[i], s = rope[i + 1];
        v[i] = a * c - b * s;
        v[i + 1] = a * s + b * c;
    }
}

/* ---- model ------------------------------------------------------------ */

/* m->h: normed input on entry, attention result (before out_proj) on return */
static void attention(lm_t *m, int li)
{
    const layer *l = &m->layers[li];
    int d = m->in.d_model, nh = m->in.n_heads, hd = d / nh, pos = m->pos;
    int h, t, i;
    size_t row = 2 * (size_t)d;
    float *kv = m->kv + (size_t)li * (size_t)m->in.ctx * row;
    float *cur = kv + (size_t)pos * row;
    const float *rope = m->rope + (size_t)pos * (size_t)hd;
    float norm = 1.0f / sqrtf((float)hd), *att = m->att;

    matvec(m, &l->qkv, m->h, m->qkv);
    for (h = 0; h < nh; h++) {
        rotate(m->qkv + h * hd, rope, hd);
        rotate(m->qkv + d + h * hd, rope, hd);
    }
    memcpy(cur, m->qkv + d, row * sizeof(float));

    for (h = 0; h < nh; h++) {
        const float *q = m->qkv + h * hd, *k = kv + h * hd, *v = k + d;
        float *o = m->h + h * hd, max = -INFINITY, sum = 0;

        for (t = 0; t <= pos; t++, k += row) {
            float s0 = 0, s1 = 0;
            for (i = 0; i < hd; i += 2) {
                s0 += q[i] * k[i];
                s1 += q[i + 1] * k[i + 1];
            }
            att[t] = (s0 + s1) * norm;
            if (att[t] > max)
                max = att[t];
        }
        for (t = 0; t <= pos; t++)
            sum += att[t] = fexp(att[t] - max);
        sum = 1.0f / sum;
        memset(o, 0, (size_t)hd * sizeof *o);
        for (t = 0; t <= pos; t++, v += row) {
            float w = att[t] * sum;
            for (i = 0; i < hd; i++)
                o[i] += w * v[i];
        }
    }
}

void lm_reset(lm_t *m)
{
    m->pos = 0;
}

int lm_pos(const lm_t *m)
{
    return m->pos;
}

const float *lm_step(lm_t *m, int id)
{
    int d = m->in.d_model, ff = m->in.d_ff, i, li;

    if (id < 0 || id >= m->in.vocab || m->pos >= m->in.ctx)
        return NULL;
    if (m->emb.f) {
        memcpy(m->x, m->emb.f + (size_t)id * (size_t)d, (size_t)d * sizeof(float));
    } else {
        const int8_t *e = m->emb.q + (size_t)id * (size_t)d;
        for (i = 0; i < d; i++)
            m->x[i] = (float)e[i] * m->emb.scale[id];
    }
    for (li = 0; li < m->in.n_layers; li++) {
        const layer *l = &m->layers[li];

        rmsnorm(m->x, l->norm1, m->eps, d, m->h);
        attention(m, li);
        matvec(m, &l->out, m->h, m->t);
        for (i = 0; i < d; i++)
            m->x[i] += m->t[i];

        rmsnorm(m->x, l->norm2, m->eps, d, m->h);
        matvec(m, &l->gate, m->h, m->gate);
        matvec(m, &l->up, m->h, m->up);
        for (i = 0; i < ff; i++)        /* SiLU(gate) * up */
            m->gate[i] = m->gate[i] / (1.0f + fexp(-m->gate[i])) * m->up[i];
        matvec(m, &l->down, m->gate, m->t);
        for (i = 0; i < d; i++)
            m->x[i] += m->t[i];
    }
    rmsnorm(m->x, m->final_norm, m->eps, d, m->h);
    matvec(m, &m->emb, m->h, m->logits);
    m->pos++;
    return m->logits;
}

int lm_argmax(const float *v, int n)
{
    int i, best = 0;
    for (i = 1; i < n; i++)
        if (v[i] > v[best])
            best = i;
    return best;
}

int lm_generate(lm_t *m, const int *prompt, int n_prompt, int max_new,
                lm_token_cb cb, void *user, int *stop)
{
    const float *logits = NULL;
    int i, n = 0, last = 0, why = LM_STOP_MAX;

    if (!m || !prompt || n_prompt < 1 || n_prompt > m->in.ctx)
        return LM_EARG;
    for (i = 0; i < n_prompt; i++)
        if (prompt[i] < 0 || prompt[i] >= m->in.vocab)
            return LM_EARG;
    lm_reset(m);
    for (i = 0; i < n_prompt; i++) {
        logits = lm_step(m, prompt[i]);
        if (cb && cb(user, -1, NULL)) {
            why = LM_STOP_CANCEL;
            goto out;
        }
    }
    while (n < max_new) {
        int id;

        if (n_prompt + n >= m->in.ctx) {
            why = LM_STOP_CTX;
            break;
        }
        if (n)
            logits = lm_step(m, last);
        id = lm_argmax(logits, m->in.vocab);
        if (id == m->in.eos) {
            why = LM_STOP_EOS;
            break;
        }
        n++;
        last = id;                      /* fed only if another is wanted */
        if (cb && cb(user, id, lm_piece(m, id))) {
            why = LM_STOP_CANCEL;
            break;
        }
    }
out:
    if (stop)
        *stop = why;
    return n;
}
