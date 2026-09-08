/* Malformed files, run under ASan and UBSan: test_bad MODEL TMPFILE.
 * Every damaged file must be refused, or, where the checksum is made to fit
 * again, at worst run and give nonsense. Never a bad access. */
#include "../lm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; \
    printf("line %d: %s\n", __LINE__, #c); } } while (0)

static uint8_t *good, *buf;
static size_t len;

static uint32_t crc_of(const uint8_t *b, size_t n)
{
    uint32_t c = ~0u;
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        if (i >= 124 && i < 128)
            continue;
        for (c ^= b[i], k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

static void fix_crc(uint8_t *b, size_t n)
{
    uint32_t c = crc_of(b, n);
    memcpy(b + 124, &c, 4);
}

/* Opens a private heap copy of exactly n bytes, so ASan sees any overread. */
static int try_mem(const uint8_t *b, size_t n, int steps)
{
    int err = 99, i, id = 1;
    uint8_t *c = malloc(n ? n : 1);
    lm_t *m;

    memcpy(c, b, n);
    m = lm_open_mem(c, n, &err);
    free(c);
    if (!m) {
        CHECK(err < 0 && strcmp(lm_strerror(err), "unknown error") != 0);
        return err;
    }
    for (i = 0; i < steps; i++) {
        lm_info in;
        const float *l;
        lm_get_info(m, &in);
        if (!(l = lm_step(m, id)))
            break;
        id = lm_argmax(l, in.vocab);
    }
    lm_close(m);
    return LM_OK;
}

static void put32(size_t off, uint32_t v)
{
    memcpy(buf, good, len);
    memcpy(buf + off, &v, 4);
}

static uint32_t rnd(void)
{
    static uint32_t s = 20261225;
    s ^= s << 13;
    s ^= s >> 17;
    return s ^= s << 5;
}

static int write_file(const char *p, const uint8_t *b, size_t n)
{
    FILE *f = fopen(p, "wb");
    size_t w = f ? fwrite(b, 1, n, f) : 0;
    return f && !fclose(f) && w == n;
}

static int cancel_after(void *user, int id, const char *piece)
{
    (void)id;
    (void)piece;
    return --*(int *)user <= 0;
}

static void api(const char *path)
{
    int err, ids[4096], n, i, stop, count;
    lm_info in;
    lm_t *m;
    char big[5000];

    CHECK(!lm_open(NULL, 0, &err) && err == LM_EARG);
    CHECK(!lm_open(path, 8, &err) && err == LM_EARG);
    CHECK(!lm_open("/nonexistent/x", 0, &err) && err == LM_EIO);
    CHECK(!lm_open("/", 0, NULL));
    CHECK(!lm_open("/dev/zero", 0, &err) && err == LM_EIO);
    CHECK(!lm_open_mem(NULL, 5, &err) && err == LM_EARG);
    lm_close(NULL);
    m = lm_open(path, LM_MMAP, &err);
    CHECK(m && err == LM_OK);
    if (!m)
        return;
    lm_get_info(m, &in);
    CHECK(!lm_step(m, -1) && !lm_step(m, in.vocab) && lm_pos(m) == 0);
    CHECK(*lm_piece(m, -1) == 0 && *lm_piece(m, in.vocab) == 0);
    CHECK(lm_encode_prompt(m, "a", ids, 3) == LM_EARG);
    CHECK(lm_encode(m, "a\xff\xc3", ids, 4096) == 3 && ids[1] == in.unk && ids[2] == in.unk);
    CHECK(lm_encode(m, "\xe1\xba\xad", ids, 4096) == 1 && ids[0] == in.unk);
    CHECK(lm_encode(m, "\xf0\x9f", ids, 4096) == 2);
    CHECK(lm_encode(m, "abc", ids, 0) == 3);
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = 0;
    n = lm_encode_prompt(m, big, ids, 4096);
    CHECK(n == in.ctx - 1);
    CHECK(lm_generate(m, ids, 0, 5, NULL, NULL, NULL) == LM_EARG);
    ids[3] = in.vocab;
    CHECK(lm_generate(m, ids, 4, 5, NULL, NULL, NULL) == LM_EARG);
    n = lm_encode_prompt(m, "hi", ids, 4096);
    CHECK(n == 5);
    count = 2;                          /* cancelled inside the prompt */
    CHECK(lm_generate(m, ids, n, 5, cancel_after, &count, &stop) == 0 &&
          stop == LM_STOP_CANCEL && lm_pos(m) == 2);
    count = n + 3;                      /* cancelled at the third new token */
    CHECK(lm_generate(m, ids, n, 50, cancel_after, &count, &stop) == 3 &&
          stop == LM_STOP_CANCEL);
    CHECK(lm_generate(m, ids, n, 4, NULL, NULL, &stop) == 4 && stop == LM_STOP_MAX);
    CHECK(lm_generate(m, ids, n, 0, NULL, NULL, &stop) == 0 && stop == LM_STOP_MAX);
    lm_reset(m);
    for (i = 0; i < in.ctx; i++)
        CHECK(lm_step(m, 10) != NULL);
    CHECK(!lm_step(m, 10));             /* context full */
    lm_close(m);
}

int main(int argc, char **argv)
{
    static const uint32_t odd[] = { 0, 1, 2, 3, 5, 127, 255, 4097, 65536, 0x7FFFFFFF,
                                    0x80000000u, 0xFFFFFFFFu, 0x7FC00000 };
    struct stat st;
    size_t off, i;
    int k, err, ran = 0;
    FILE *f;

    if (argc != 3 || stat(argv[1], &st) || !(f = fopen(argv[1], "rb")))
        return 2;
    len = (size_t)st.st_size;
    good = malloc(len);
    buf = malloc(len + 64);
    if (fread(good, 1, len, f) != len)
        return 2;
    fclose(f);
    memset(buf, 0, len + 64);

    api(argv[1]);
    CHECK(try_mem(good, len, 3) == LM_OK);

    /* cut short, or with bytes added */
    for (i = 0; i <= 200; i++)
        CHECK(try_mem(good, i, 0) < 0);
    for (i = 1; i < 40; i++)
        CHECK(try_mem(good, len - i, 0) == LM_ESIZE);
    for (i = 0; i < 20; i++)
        CHECK(try_mem(good, rnd() % len, 0) < 0);
    memcpy(buf, good, len);
    CHECK(try_mem(buf, len + 1, 0) == LM_ESIZE);

    /* every header field with odd values: once as is, once with a good CRC */
    for (off = 0; off < 128; off += 4)
        for (i = 0; i < sizeof odd / sizeof *odd; i++) {
            put32(off, odd[i]);
            if (memcmp(buf, good, 128) == 0)
                continue;
            CHECK(try_mem(buf, len, 0) < 0);
            if (off >= 16 && off < 72) {
                fix_crc(buf, len);
                try_mem(buf, len, 2);
            }
        }

    /* one flipped bit anywhere is noticed */
    for (i = 0; i < 40; i++) {
        off = rnd() % len;
        memcpy(buf, good, len);
        buf[off] ^= (uint8_t)(1u << rnd() % 8);
        CHECK(try_mem(buf, len, 0) < 0);
    }

    /* bad token table with a good CRC */
    for (k = 0; k < 6; k++) {
        static const uint8_t bad[6][8] = {
            { 0 }, { 7, 'a', 'b', 'c', 'd', 'e', 'f', 'g' }, { 255, 'a' },
            { 2, 'a' }, { 1, 'a', 'b' }, { 1, 'a', 0, 0, 0, 0, 0, 'z' } };
        memcpy(buf, good, len);
        memcpy(buf + 128 + 8 * 50, bad[k], 8);
        fix_crc(buf, len);
        CHECK(try_mem(buf, len, 0) == LM_EFORMAT);
    }

    /* random weights with a good CRC: inf, NaN and -128 must not hurt */
    for (k = 0; k < 6; k++) {
        size_t body = 128 + 8 * 101;
        memcpy(buf, good, len);
        for (i = body; i + 4 <= len; i += 4) {
            uint32_t v = k == 0 ? 0x7FC00000 : k == 1 ? 0x7F800000 : k == 2 ? 0x7F7FFFFF :
                         k == 3 ? 0x80808080u : k == 4 ? 0 : rnd();
            memcpy(buf + i, &v, 4);
        }
        fix_crc(buf, len);
        err = try_mem(buf, len, 3);
        CHECK(err == LM_OK);
        ran += err == LM_OK;
    }

    /* the same through files, both ways of opening */
    for (k = 0; k < 2; k++) {
        unsigned fl = k ? LM_MMAP : 0;
        CHECK(write_file(argv[2], good, 0) && !lm_open(argv[2], fl, &err) && err == LM_EFORMAT);
        CHECK(write_file(argv[2], good, len / 2) && !lm_open(argv[2], fl, &err) && err == LM_ESIZE);
        memcpy(buf, good, len);
        buf[len - 1] ^= 1;
        CHECK(write_file(argv[2], buf, len) && !lm_open(argv[2], fl, &err) && err == LM_ECRC);
    }
    unlink(argv[2]);
    free(good);
    free(buf);
    printf("test_bad: %d checks, %d failed (%d nonsense models ran)\n", checks, fails, ran);
    return fails != 0;
}
