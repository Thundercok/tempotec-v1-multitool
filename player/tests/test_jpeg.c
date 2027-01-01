/* Host check of the JPEG decoder and of the cover helpers.
 * The pictures in tests/jpeg/ come from tests/jpeg/make_fixtures.py and all
 * hold one pattern, recomputed here. Run from player/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cover.h"
#include "jpeg.h"
#include "png.h"
#include "tags.h"

static int fails;

#define CHECK(cond, ...)                         \
    do {                                         \
        if (cond) {                              \
            printf("PASS ");                     \
        } else {                                 \
            printf("FAIL ");                     \
            fails++;                             \
        }                                        \
        printf(__VA_ARGS__);                     \
        printf("\n");                            \
    } while (0)

static void expect(int w, int h, int x, int y, int grey, int out[3])
{
    int r = x * 255 / (w - 1), g = y * 255 / (h - 1), b = (x + y) * 255 / (w + h - 2);
    out[0] = grey ? g : r;
    out[1] = g;
    out[2] = grey ? g : b;
}

/* Largest and mean channel error of a full-size decode against the pattern. */
static void compare(const cover_img_t *img, int grey, int *maxerr, double *mean)
{
    long sum = 0;
    int mx = 0;
    for (int y = 0; y < img->h; y++)
        for (int x = 0; x < img->w; x++) {
            uint32_t c = img->px[y * img->w + x];
            int got[3] = {(int)(c >> 16 & 255), (int)(c >> 8 & 255), (int)(c & 255)}, want[3];
            expect(img->w, img->h, x, y, grey, want);
            for (int k = 0; k < 3; k++) {
                int d = abs(got[k] - want[k]);
                sum += d;
                if (d > mx)
                    mx = d;
            }
        }
    *maxerr = mx;
    *mean = (double)sum / (3.0 * img->w * img->h);
}

static uint8_t *slurp(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n);
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) {
        free(d);
        d = NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return d;
}

static void touch(const char *path)
{
    FILE *f = fopen(path, "w");
    if (f)
        fclose(f);
}

static int copy(const char *from, const char *to)
{
    size_t n;
    uint8_t *d = slurp(from, &n);
    FILE *f = fopen(to, "wb");
    int ok = d && f && fwrite(d, 1, n, f) == n;
    if (f)
        fclose(f);
    free(d);
    return ok;
}

static void put_be32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static int write_flac_with_cover(const char *path, const char *jpg_path, unsigned pic_type)
{
    size_t jsz = 0;
    uint8_t *jpg = slurp(jpg_path, &jsz);
    if (!jpg)
        return 0;
    const char *mime = "image/jpeg";
    unsigned mlen = (unsigned)strlen(mime);
    unsigned blen = 4 + 4 + mlen + 4 + 16 + 4 + (unsigned)jsz;
    FILE *f = fopen(path, "wb");
    if (!f) {
        free(jpg);
        return 0;
    }
    unsigned char hdr[4] = {0x80 | 6, (unsigned char)(blen >> 16), (unsigned char)(blen >> 8),
                            (unsigned char)blen};
    unsigned char u[4];
    fwrite("fLaC", 1, 4, f);
    fwrite(hdr, 1, 4, f);
    put_be32(u, pic_type); fwrite(u, 1, 4, f);
    put_be32(u, mlen); fwrite(u, 1, 4, f);
    fwrite(mime, 1, mlen, f);
    put_be32(u, 0); fwrite(u, 1, 4, f); /* description len */
    unsigned char zeros[16] = {0};
    fwrite(zeros, 1, 16, f);
    put_be32(u, (unsigned)jsz); fwrite(u, 1, 4, f);
    fwrite(jpg, 1, jsz, f);
    fclose(f);
    free(jpg);
    return 1;
}

static int write_mp3_with_cover(const char *path, const char *jpg_path, unsigned pic_type)
{
    size_t jsz = 0;
    uint8_t *jpg = slurp(jpg_path, &jsz);
    if (!jpg)
        return 0;
    const char *mime = "image/jpeg";
    unsigned fsz = 1 + (unsigned)strlen(mime) + 1 + 1 + 1 + (unsigned)jsz;
    unsigned tsz = 10 + fsz;
    FILE *f = fopen(path, "wb");
    if (!f) {
        free(jpg);
        return 0;
    }
    unsigned char id3[10] = {'I', 'D', '3', 3, 0, 0,
                             (unsigned char)((tsz >> 21) & 0x7F),
                             (unsigned char)((tsz >> 14) & 0x7F),
                             (unsigned char)((tsz >> 7) & 0x7F),
                             (unsigned char)(tsz & 0x7F)};
    unsigned char fh[10] = {'A', 'P', 'I', 'C', 0, 0, 0, 0, 0, 0};
    put_be32(fh + 4, fsz);
    fwrite(id3, 1, 10, f);
    fwrite(fh, 1, 10, f);
    fputc(0, f); /* latin1 */
    fwrite(mime, 1, strlen(mime) + 1, f);
    fputc((int)pic_type, f);
    fputc(0, f); /* empty description */
    fwrite(jpg, 1, jsz, f);
    fclose(f);
    free(jpg);
    return 1;
}

static int test_file_decode(const char *path, int min_w, int min_h, cover_img_t *out)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    uint8_t h[8] = {0};
    size_t n = fread(h, 1, 8, f);
    fclose(f);
    if (n >= 8 && memcmp(h, sig, 8) == 0)
        return png_decode_file(path, min_w, min_h, out);
    return jpeg_decode_file(path, min_w, min_h, out);
}

static int test_mem_decode(const uint8_t *data, size_t size, int min_w, int min_h, cover_img_t *out)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (size >= 8 && memcmp(data, sig, 8) == 0)
        return png_decode(data, size, min_w, min_h, out);
    return jpeg_decode(data, size, min_w, min_h, out);
}

static size_t make_png_2x2(uint8_t *out, int rgba)
{
    /* 2x2 PNG using uncompressed DEFLATE (BTYPE=0) and filter=0 (RGB) or filter=1 (RGBA). */
    uint8_t raw[2 * (1 + 2 * 4)];
    size_t rlen;
    if (!rgba) {
        uint8_t rgb[14] = {
            0, 0xFF, 0x00, 0x00,  0x00, 0xFF, 0x00,
            0, 0x00, 0x00, 0xFF,  0xFF, 0xFF, 0xFF,
        };
        memcpy(raw, rgb, sizeof rgb);
        rlen = sizeof rgb;
    } else {
        /* Row 0: filter=1 (Sub): (200,100,0,255), delta (0,0,0,0) -> (200,100,0,255)
         * Row 1: filter=0 (None): (100,0,0,128), (0,255,0,255) */
        uint8_t a[18] = {
            1, 200, 100, 0, 255,  0, 0, 0, 0,
            0, 100, 0, 0, 128,    0, 255, 0, 255,
        };
        memcpy(raw, a, sizeof a);
        rlen = sizeof a;
    }
    size_t idat_len = 2 + 5 + rlen + 4;
    size_t p = 0;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    memcpy(out + p, sig, 8); p += 8;
    /* IHDR */
    put_be32(out + p, 13); p += 4;
    memcpy(out + p, "IHDR", 4); p += 4;
    put_be32(out + p, 2); p += 4;
    put_be32(out + p, 2); p += 4;
    out[p++] = 8;
    out[p++] = (uint8_t)(rgba ? 6 : 2);
    out[p++] = 0; out[p++] = 0; out[p++] = 0;
    put_be32(out + p, 0); p += 4; /* CRC ignored by decoder */
    /* IDAT */
    put_be32(out + p, (unsigned)idat_len); p += 4;
    memcpy(out + p, "IDAT", 4); p += 4;
    out[p++] = 0x78; out[p++] = 0x01; /* zlib header */
    out[p++] = 0x01; /* BFINAL=1, BTYPE=0 */
    out[p++] = (uint8_t)(rlen & 0xFF); out[p++] = (uint8_t)(rlen >> 8);
    out[p++] = (uint8_t)(~rlen & 0xFF); out[p++] = (uint8_t)((~rlen >> 8) & 0xFF);
    memcpy(out + p, raw, rlen); p += rlen;
    put_be32(out + p, 0); p += 4; /* adler32 ignored */
    put_be32(out + p, 0); p += 4; /* CRC */
    /* IEND */
    put_be32(out + p, 0); p += 4;
    memcpy(out + p, "IEND", 4); p += 4;
    put_be32(out + p, 0); p += 4;
    return p;
}

int main(void)
{
    static const struct {
        const char *file;
        int w, h, grey, maxerr;
        double maxmean;
    } pics[] = {
        {"tests/jpeg/s444.jpg", 64, 48, 0, 8, 2.0},
        {"tests/jpeg/s422.jpg", 50, 30, 0, 12, 2.0},
        {"tests/jpeg/s420.jpg", 61, 37, 0, 12, 2.0},
        {"tests/jpeg/s440.jpg", 40, 36, 0, 12, 2.0},
        {"tests/jpeg/grey.jpg", 33, 17, 1, 8, 2.0},
        {"tests/jpeg/restart.jpg", 72, 40, 0, 12, 2.0},
        {"tests/jpeg/big444.jpg", 500, 500, 0, 8, 2.0},
        {"tests/jpeg/progressive.jpg", 32, 32, 0, 12, 2.5},
        {"tests/jpeg/progressive_rst.jpg", 61, 37, 0, 12, 2.0},
        {"tests/jpeg/progressive_grey.jpg", 33, 17, 1, 8, 2.0},
    };
    for (size_t i = 0; i < sizeof pics / sizeof pics[0]; i++) {
        cover_img_t img;
        int rc = jpeg_decode_file(pics[i].file, 0, 0, &img);
        CHECK(rc == 0 && img.w == pics[i].w && img.h == pics[i].h, "%s decodes at %dx%d (rc %d, err %d, got %dx%d)",
              pics[i].file, pics[i].w, pics[i].h, rc, jpeg_last_error(), img.w, img.h);
        if (rc == 0) {
            int mx;
            double mean;
            compare(&img, pics[i].grey, &mx, &mean);
            CHECK(mx <= pics[i].maxerr && mean < pics[i].maxmean,
                  "%s matches the pattern: largest error %d, mean %.2f", pics[i].file, mx, mean);
        }
        cover_free(&img);
    }

    /* Progressive output must match baseline pixel-for-pixel at the same settings. */
    {
        cover_img_t base = {0, 0, NULL}, prog = {0, 0, NULL};
        int r1 = jpeg_decode_file("tests/jpeg/s420.jpg", 0, 0, &base);
        int r2 = jpeg_decode_file("tests/jpeg/progressive_rst.jpg", 0, 0, &prog);
        CHECK(r1 == 0 && r2 == 0 && base.w == prog.w && base.h == prog.h &&
                  memcmp(base.px, prog.px, (size_t)base.w * base.h * sizeof *base.px) == 0,
              "progressive_rst.jpg matches baseline s420.jpg pixel-for-pixel");
        cover_free(&base);
        cover_free(&prog);
        r1 = jpeg_decode_file("tests/jpeg/grey.jpg", 0, 0, &base);
        r2 = jpeg_decode_file("tests/jpeg/progressive_grey.jpg", 0, 0, &prog);
        CHECK(r1 == 0 && r2 == 0 && base.w == prog.w && base.h == prog.h &&
                  memcmp(base.px, prog.px, (size_t)base.w * base.h * sizeof *base.px) == 0,
              "progressive_grey.jpg matches baseline grey.jpg pixel-for-pixel");
        cover_free(&base);
        cover_free(&prog);
    }

    /* Broken files with huge coefficients: quant tables forced to 255, and a
     * fuzzed file. The IDCT sums used to overflow int (undefined behaviour,
     * seen with -fsanitize=undefined); now coefficients are clamped. The
     * result is junk pixels, the same each time. `make check-san` runs this
     * under the sanitizers. */
    {
        static const char *srcs[] = {"tests/jpeg/s444.jpg", "tests/jpeg/progressive.jpg"};
        for (size_t i = 0; i < sizeof srcs / sizeof srcs[0]; i++) {
            FILE *f = fopen(srcs[i], "rb");
            static unsigned char buf[1 << 16];
            size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
            if (f)
                fclose(f);
            int forced = 0;
            for (size_t k = 2; k + 4 < n;) {
                if (buf[k] != 0xFF)
                    break;
                size_t len = (size_t)buf[k + 2] << 8 | buf[k + 3];
                if (buf[k + 1] == 0xDB && k + 2 + len <= n) {
                    for (size_t j = k + 4; j < k + 2 + len; j += 65)
                        if ((buf[j] >> 4) == 0) {
                            memset(buf + j + 1, 255, 64);
                            forced++;
                        }
                }
                if (buf[k + 1] == 0xDA)
                    break;
                k += 2 + len;
            }
            cover_img_t a = {0, 0, NULL}, b = {0, 0, NULL};
            int r1 = jpeg_decode(buf, n, 0, 0, &a);
            int r2 = jpeg_decode(buf, n, 0, 0, &b);
            CHECK(forced > 0 && r1 == r2 &&
                      (r1 != 0 || (a.w == b.w && a.h == b.h &&
                                   memcmp(a.px, b.px, (size_t)a.w * a.h * sizeof *a.px) == 0)),
                  "%s with quant tables at 255 decodes the same twice (rc %d, %d tables)", srcs[i], r1, forced);
            cover_free(&a);
            cover_free(&b);
        }
        cover_img_t a = {0, 0, NULL};
        int rc = jpeg_decode_file("tests/jpeg/broken_coef.jpg", 0, 0, &a);
        CHECK(rc == 0 || rc == -1, "tests/jpeg/broken_coef.jpg (fuzzed) returns (rc %d)", rc);
        cover_free(&a);
    }

    /* Shrink: the largest of 1/2, 1/4, 1/8 that keeps at least the size asked. */
    static const struct {
        int min_w, min_h, w, h;
    } shrinks[] = {
        {122, 122, 125, 125}, {250, 250, 250, 250}, {251, 1, 500, 500}, {1, 1, 63, 63}, {0, 0, 500, 500},
    };
    for (size_t i = 0; i < sizeof shrinks / sizeof shrinks[0]; i++) {
        cover_img_t img;
        int rc = jpeg_decode_file("tests/jpeg/big444.jpg", shrinks[i].min_w, shrinks[i].min_h, &img);
        CHECK(rc == 0 && img.w == shrinks[i].w && img.h == shrinks[i].h, "500x500 asked for at least %dx%d: %dx%d",
              shrinks[i].min_w, shrinks[i].min_h, img.w, img.h);
        if (rc == 0 && img.w == 125) {
            /* Each output pixel is the mean of a 4x4 block; the pattern is
             * linear, so it matches the pattern at the block centre. */
            int mx = 0;
            for (int y = 0; y < img.h; y++)
                for (int x = 0; x < img.w; x++) {
                    uint32_t c = img.px[y * img.w + x];
                    int want_r = (x * 4 * 255 + 255 * 3 / 2) / 499, want_g = (y * 4 * 255 + 255 * 3 / 2) / 499;
                    int dr = abs((int)(c >> 16 & 255) - want_r), dg = abs((int)(c >> 8 & 255) - want_g);
                    if (dr > mx)
                        mx = dr;
                    if (dg > mx)
                        mx = dg;
                }
            CHECK(mx <= 6, "the 1/4 picture averages 4x4 blocks: largest error %d", mx);
        }
        cover_free(&img);
    }

    cover_img_t img;
    {
        /* Arithmetic-coded JPEG (SOF9) is refused as unsupported. */
        static const uint8_t arith_jpg[] = {
            0xFF, 0xD8, 0xFF, 0xC9, 0x00, 0x0B, 0x08, 0x00, 0x10, 0x00, 0x10, 0x01, 0x01, 0x11, 0x00, 0xFF, 0xD9
        };
        CHECK(jpeg_decode(arith_jpg, sizeof arith_jpg, 0, 0, &img) == JPEG_EUNSUPPORTED && img.px == NULL,
              "an arithmetic JPEG (SOF9) is refused as unsupported");
    }
    CHECK(jpeg_decode_file("tests/jpeg/make_fixtures.py", 0, 0, &img) == -1 && jpeg_last_error() == JPEG_EBADDATA,
          "a file that is not a JPEG is refused as bad data");
    CHECK(jpeg_decode_file("tests/jpeg/missing.jpg", 0, 0, &img) == -1, "a missing file fails");
    {
        /* A progressive file of empty DC-refinement scans: each one walks
         * every block, so their number is capped (one cover thread, and
         * power-off waits for it). */
        uint8_t head[2 + 4 + 65 + 13];                       /* SOI, DQT, SOF2 */
        static const uint8_t sof2[] = {0xFF, 0xC2, 0x00, 0x0B, 0x08, 0x01, 0x00, 0x01, 0x00,
                                       0x01, 0x01, 0x11, 0x00};     /* 256x256, one component */
        head[0] = 0xFF; head[1] = 0xD8;
        head[2] = 0xFF; head[3] = 0xDB; head[4] = 0x00; head[5] = 0x43; head[6] = 0x00;
        memset(head + 7, 1, 64);                                   /* one quant table, all 1 */
        memcpy(head + 71, sof2, sizeof sof2);
        static const uint8_t sos[] = {0xFF, 0xDA, 0x00, 0x08, 0x01, 0x01, 0x00, 0x00, 0x00, 0x10};
        size_t nscan = JPEG_MAX_SCANS + 50, len = sizeof head + nscan * sizeof sos + 2;
        uint8_t *buf = malloc(len);
        if (buf) {
            memcpy(buf, head, sizeof head);
            for (size_t i = 0; i < nscan; i++)
                memcpy(buf + sizeof head + i * sizeof sos, sos, sizeof sos);
            buf[len - 2] = 0xFF;
            buf[len - 1] = 0xD9;
        }
        CHECK(buf && jpeg_decode(buf, len, 0, 0, &img) == JPEG_EUNSUPPORTED && img.px == NULL,
              "a JPEG with more than %d progressive scans is refused", JPEG_MAX_SCANS);
        cover_free(&img);
        free(buf);
    }

    /* Broken files: every cut of a picture, and flipped bytes, must not crash. */
    {
        static const char *fuzz_files[] = {"tests/jpeg/s420.jpg", "tests/jpeg/progressive_rst.jpg"};
        for (size_t fi = 0; fi < 2; fi++) {
            size_t n;
            uint8_t *d = slurp(fuzz_files[fi], &n);
            int ok = 0, bad = 0;
            for (size_t cut = 0; d && cut < n; cut += 7) {
                int rc = jpeg_decode(d, cut, 0, 0, &img);
                rc == 0 ? ok++ : bad++;
                cover_free(&img);
            }
            uint8_t *m = d ? malloc(n) : NULL;
            unsigned seed = 1u + (unsigned)fi * 97u;
            for (int t = 0; m && t < 400; t++) {
                memcpy(m, d, n);
                for (int k = 0; k < 4; k++) {
                    seed = seed * 1103515245u + 12345u;
                    m[(seed >> 8) % n] ^= (uint8_t)(1u << ((seed >> 4) & 7));
                }
                jpeg_decode(m, n, 0, 0, &img);
                cover_free(&img);
            }
            CHECK(d && bad > 0, "cut and flipped %s return without crashing (%d cuts refused, %d decoded)",
                  fuzz_files[fi], bad, ok);
            free(m);
            free(d);
        }
    }

    /* cover_fit */
    int w, h;
    cover_fit(500, 500, 122, 122, &w, &h);
    CHECK(w == 122 && h == 122, "square into square: %dx%d", w, h);
    cover_fit(600, 300, 122, 122, &w, &h);
    CHECK(w == 122 && h == 61, "wide picture: %dx%d", w, h);
    cover_fit(300, 600, 122, 122, &w, &h);
    CHECK(w == 61 && h == 122, "tall picture: %dx%d", w, h);
    cover_fit(50, 40, 122, 122, &w, &h);
    CHECK(w == 122 && h == 98, "small picture grows to fit: %dx%d", w, h);
    cover_fit(0, 40, 122, 122, &w, &h);
    CHECK(w == 0 && h == 0, "an empty picture fits as 0x0");

    /* cover_scale */
    {
        uint32_t src[4] = {0x000000, 0xFFFFFF, 0xFF0000, 0x0000FF}, dst[4];
        cover_scale(src, 2, 2, dst, 1, 1);
        CHECK(dst[0] == 0x804080, "2x2 into 1x1 averages: %06X", (unsigned)dst[0]);
        cover_scale(src, 2, 2, dst, 2, 2);
        CHECK(memcmp(src, dst, sizeof src) == 0, "same size copies");
        uint32_t one = 0x123456, four[4];
        cover_scale(&one, 1, 1, four, 2, 2);
        CHECK(four[0] == one && four[3] == one, "1x1 into 2x2 repeats the pixel");
    }

    /* cover_find and the loader, in a temporary album folder. */
    char dir[] = "/tmp/test_jpeg_XXXXXX";
    if (mkdtemp(dir)) {
        char track[512], p[512], found[512];
        snprintf(track, sizeof track, "%s/01 Song.flac", dir);
        touch(track);
        CHECK(!cover_find(track, found, sizeof found), "no cover file: none found");
        snprintf(p, sizeof p, "%s/._cover.jpg", dir);
        touch(p);
        snprintf(p, sizeof p, "%s/cover.gif", dir);
        touch(p);
        snprintf(p, sizeof p, "%s/Front.JPEG", dir);
        CHECK(copy("tests/jpeg/s444.jpg", p), "made Front.JPEG");
        CHECK(cover_find(track, found, sizeof found) && strstr(found, "/Front.JPEG"),
              "Front.JPEG found, ._cover.jpg and cover.gif skipped: %s", found);
        snprintf(p, sizeof p, "%s/Folder.jpg", dir);
        CHECK(copy("tests/jpeg/progressive.jpg", p), "made Folder.jpg");
        CHECK(cover_find(track, found, sizeof found) && strstr(found, "/Folder.jpg"), "folder comes before front: %s",
              found);

        cover_set_decoder(test_file_decode);
        cover_set_mem_decoder(test_mem_decode);
        cover_want(track, 122, 122);
        cover_wait();
        const cover_img_t *c = cover_current();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 122,
              "a progressive Folder.jpg (32x32) loads fitted to 122x122");
        unlink(p);
        {
            char badc[512];
            snprintf(badc, sizeof badc, "%s/cover.jpg", dir);
            FILE *bf = fopen(badc, "wb");
            if (bf) {
                fputs("not a jpeg", bf);
                fclose(bf);
            }
            cover_want(track, 122, 122);
            cover_wait();
            CHECK(cover_poll() && cover_status() == COVER_BAD && !cover_current(),
                  "a corrupt cover.jpg shows as unreadable");
            unlink(badc);
        }
        cover_want(track, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 92,
              "Front.JPEG (64x48) loads fitted to 122x92");
        char track2[512];
        snprintf(track2, sizeof track2, "%s/02 Other.flac", dir);
        touch(track2);
        cover_want(track2, 122, 122);
        cover_wait();
        CHECK(!cover_poll() && cover_current() && cover_status() == COVER_OK,
              "a second track in the same folder keeps the cover without a new decode");
        snprintf(p, sizeof p, "%s/Front.JPEG", dir);
        unlink(p);
        cover_want(track, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_NONE && !cover_current(), "cover removed: none shown");

        /* Embedded FLAC PICTURE and MP3 ID3v2 APIC */
        char eflac[512], emp3[512], ebad[512];
        snprintf(eflac, sizeof eflac, "%s/03 Embedded.flac", dir);
        snprintf(emp3, sizeof emp3, "%s/04 Embedded.mp3", dir);
        snprintf(ebad, sizeof ebad, "%s/05 Prog.mp3", dir);
        CHECK(write_flac_with_cover(eflac, "tests/jpeg/s444.jpg", 3), "wrote FLAC with PICTURE");
        CHECK(write_mp3_with_cover(emp3, "tests/jpeg/s420.jpg", 3), "wrote MP3 with APIC");
        CHECK(write_mp3_with_cover(ebad, "tests/jpeg/progressive.jpg", 3), "wrote MP3 with progressive APIC");

        unsigned char *edata = NULL;
        unsigned esize = 0;
        CHECK(tags_cover(eflac, &edata, &esize) == 1 && edata && esize > 0, "tags_cover extracts FLAC PICTURE");
        free(edata);
        edata = NULL;
        CHECK(tags_cover(emp3, &edata, &esize) == 1 && edata && esize > 0, "tags_cover extracts MP3 APIC");
        {
            FILE *jf = fopen("tests/jpeg/s420.jpg", "rb");
            unsigned char *want = malloc(esize + 1);
            size_t wn = jf && want ? fread(want, 1, esize + 1, jf) : 0;
            CHECK(wn == esize && memcmp(want, edata, esize) == 0, "MP3 APIC bytes match the JPEG written");
            free(want);
            if (jf)
                fclose(jf);
        }
        free(edata);
        {
            /* two APIC frames: "other" (0) then front (3); then "other" alone */
            static const unsigned char other[] = "APIC\0\0\0\x0e\0\0\0image/\0\x00\0AAAA";
            static const unsigned char front[] = "APIC\0\0\0\x0e\0\0\0image/\0\x03\0BBBB";
            char two[512];
            snprintf(two, sizeof two, "%s/06 Two.mp3", dir);
            for (int pass = 0; pass < 2; pass++) {
                unsigned body = pass == 0 ? 2u * 24u : 24u;
                unsigned char hdr[10] = {'I', 'D', '3', 3, 0, 0, 0, 0, 0, (unsigned char)body};
                FILE *tf = fopen(two, "wb");
                fwrite(hdr, 1, 10, tf);
                fwrite(other, 1, 24, tf);
                if (pass == 0)
                    fwrite(front, 1, 24, tf);
                fclose(tf);
                edata = NULL;
                esize = 0;
                int got = tags_cover(two, &edata, &esize);
                if (pass == 0)
                    CHECK(got == 1 && esize == 4 && memcmp(edata, "BBBB", 4) == 0, "the front-cover APIC wins over an earlier one");
                else
                    CHECK(got == 1 && esize == 4 && memcmp(edata, "AAAA", 4) == 0, "a lone non-front APIC is still used");
                free(edata);
            }
            unlink(two);
        }

        cover_want(eflac, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 92,
              "FLAC embedded cover (64x48) loads fitted to 122x92");

        cover_want(emp3, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 74,
              "MP3 embedded cover (61x37) loads fitted to 122x74");

        cover_want(ebad, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 122,
              "MP3 progressive embedded cover (32x32) loads fitted to 122x122");

        /* PNG decoding + embedded PNG in FLAC */
        uint8_t png_rgb[128], png_rgba[128];
        size_t png_rgb_sz = make_png_2x2(png_rgb, 0);
        size_t png_rgba_sz = make_png_2x2(png_rgba, 1);
        cover_img_t pimg = {0, 0, NULL};
        CHECK(png_decode(png_rgb, png_rgb_sz, 0, 0, &pimg) == 0 && pimg.w == 2 && pimg.h == 2 &&
                  pimg.px[0] == 0xFF0000 && pimg.px[1] == 0x00FF00 &&
                  pimg.px[2] == 0x0000FF && pimg.px[3] == 0xFFFFFF,
              "png_decode decodes 2x2 RGB PNG");
        cover_free(&pimg);
        CHECK(png_decode(png_rgba, png_rgba_sz, 0, 0, &pimg) == 0 && pimg.w == 2 && pimg.h == 2 &&
                  pimg.px[0] == 0xC86400 && pimg.px[1] == 0xC86400 && pimg.px[3] == 0x00FF00,
              "png_decode decodes 2x2 RGBA PNG with Sub filter");
        cover_free(&pimg);
        CHECK(png_decode(png_rgb, 12, 0, 0, &pimg) == -1, "truncated PNG is refused");

        char png_tmp[512], epng[512];
        snprintf(png_tmp, sizeof png_tmp, "%s/tmp.png", dir);
        snprintf(epng, sizeof epng, "%s/06 Png.flac", dir);
        FILE *pf = fopen(png_tmp, "wb");
        if (pf) {
            fwrite(png_rgb, 1, png_rgb_sz, pf);
            fclose(pf);
        }
        CHECK(write_flac_with_cover(epng, png_tmp, 3), "wrote FLAC with embedded PNG");
        cover_want(epng, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 122,
              "FLAC embedded PNG (2x2) loads fitted to 122x122");

        /* Folder cover.png discovery and decoding */
        snprintf(p, sizeof p, "%s/cover.png", dir);
        CHECK(copy(png_tmp, p), "made folder cover.png");
        CHECK(cover_find(track, found, sizeof found) && strstr(found, "/cover.png"),
              "cover.png found in folder: %s", found);
        cover_want(track, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 122,
              "folder cover.png (2x2) loads fitted to 122x122");
        unlink(p);

        /* Broken folder cover falls back to embedded cover */
        snprintf(p, sizeof p, "%s/Folder.jpg", dir);
        {
            FILE *bf = fopen(p, "wb");
            if (bf) {
                fputs("corrupt jpeg", bf);
                fclose(bf);
            }
        }
        cover_want(eflac, 122, 122);
        cover_wait();
        CHECK(cover_poll() && cover_status() == COVER_OK && (c = cover_current()) && c->w == 122 && c->h == 92,
              "unreadable folder cover falls back to FLAC embedded art");
        unlink(p);

        unlink(png_tmp);
        unlink(epng);

        cover_stop();

        unlink(eflac);
        unlink(emp3);
        unlink(ebad);
        unlink(track);
        unlink(track2);
        snprintf(p, sizeof p, "%s/._cover.jpg", dir);
        unlink(p);
        snprintf(p, sizeof p, "%s/cover.gif", dir);
        unlink(p);
        rmdir(dir);
    }

    /* A PICTURE whose data_len is near 4 GB must not wrap the 32-bit sum
     * and look as if it fits in a 32-byte block. */
    {
        char wrap[] = "/tmp/flac-cover-wrapXXXXXX";
        int fd = mkstemp(wrap);
        unsigned char *data = NULL, pic[32];
        unsigned size = 0;
        FILE *f;
        CHECK(fd >= 0, "wrap fixture created");
        if (fd >= 0) {
            memset(pic, 0, sizeof pic);
            pic[3] = 3;                 /* front cover */
            pic[28] = 0xff;             /* data_len = 0xfffffff0 */
            pic[29] = 0xff;
            pic[30] = 0xff;
            pic[31] = 0xf0;
            f = fdopen(fd, "wb");
            CHECK(f != NULL, "wrap fixture opened");
            if (f) {
                fwrite("fLaC", 1, 4, f);
                fputc(0x80 | 6, f);     /* last block, PICTURE */
                fputc(0, f);
                fputc(0, f);
                fputc(32, f);
                fwrite(pic, 1, 32, f);
                fclose(f);
                CHECK(tags_cover(wrap, &data, &size) == 0 && data == NULL,
                      "FLAC cover with a wrapping data_len is refused");
                free(data);
            }
            unlink(wrap);
        }
    }

    printf("%s: %d failed\n", fails ? "FAIL" : "OK", fails);
    return fails ? 1 : 0;
}
