#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef PLAYER_DEVICE
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

/* The drawing buffer is 0xRRGGBB per pixel; the panel is packed on present. */
static uint32_t *buf;
static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static int W, H;
int ui_theme_accent = 0;
int ui_high_contrast = 0;

/* Panel (device only). */
static uint8_t *fb;
static int fb_fd = -1;
#ifdef PLAYER_DEVICE
static size_t fb_len;
static int fb_stride;
static unsigned rl, ro, gl, go, bl, bo;
static struct fb_var_screeninfo panel_var;
#endif

int gfx_open_memory(int w, int h)
{
    gfx_close();
    W = w;
    H = h;
    buf = calloc((size_t)w * h, sizeof *buf);
    return buf ? 0 : -1;
}

#ifdef PLAYER_DEVICE
int gfx_open_device(const char *path)
{
    gfx_close();
    int fd = open(path, O_RDWR);
    if (fd < 0)
        return -1;
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0 ||
        ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 || var.bits_per_pixel != 16) {
        close(fd);
        return -1;
    }
    void *m = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        close(fd);
        return -1;
    }
    rl = var.red.length;   ro = var.red.offset;
    gl = var.green.length; go = var.green.offset;
    bl = var.blue.length;  bo = var.blue.offset;
    panel_var = var;
    panel_var.yoffset = 0;
    W = (int)var.xres;
    H = (int)var.yres;
    buf = calloc((size_t)W * H, sizeof *buf);
    if (!buf) {
        munmap(m, fix.smem_len);
        close(fd);
        return -1;
    }
    fb = m;
    fb_len = fix.smem_len;
    fb_fd = fd;
    fb_stride = (int)fix.line_length;
    return 0;
}

/* Per-channel dither tables: lut[c][bayer cell][value] is the packed 16-bit
 * contribution, so a pixel is three loads and two ORs. Built on first use. */
static uint16_t lut_r[16][256], lut_g[16][256], lut_b[16][256];
static int lut_ready;
static uint32_t *shadow;   /* the frame the panel already shows */

static void lut_build(void)
{
    for (int cell = 0; cell < 16; cell++) {
        unsigned bv = bayer[cell >> 2][cell & 3];
        for (unsigned v = 0; v < 256; v++) {
            unsigned r = v + (bv * (1u << (8 - rl)) / 16);
            unsigned g = v + (bv * (1u << (8 - gl)) / 16);
            unsigned b = v + (bv * (1u << (8 - bl)) / 16);
            lut_r[cell][v] = (uint16_t)(((r > 255 ? 255 : r) >> (8 - rl)) << ro);
            lut_g[cell][v] = (uint16_t)(((g > 255 ? 255 : g) >> (8 - gl)) << go);
            lut_b[cell][v] = (uint16_t)(((b > 255 ? 255 : b) >> (8 - bl)) << bo);
        }
    }
    lut_ready = 1;
}

void gfx_invalidate(void)
{
    free(shadow);
    shadow = NULL;
}

void gfx_present(void)
{
    if (fb_fd < 0)
        return;
    if (!lut_ready)
        lut_build();
    int full = 0;
    if (!shadow) {
        shadow = malloc((size_t)W * H * sizeof *shadow);
        full = 1;
    }
    int changed = 0;
    for (int y = 0; y < H; y++) {
        const uint32_t *src = buf + (size_t)y * W;
        uint32_t *old = shadow ? shadow + (size_t)y * W : NULL;
        if (!full && old && memcmp(src, old, (size_t)W * sizeof *src) == 0)
            continue;
        int from = 0, to = W;          /* only from the first pixel that changed to the last */
        if (!full && old) {
            while (src[from] == old[from])
                from++;
            while (src[to - 1] == old[to - 1])
                to--;
        }
        if (old)
            memcpy(old + from, src + from, (size_t)(to - from) * sizeof *src);
        uint16_t *row = (uint16_t *)(fb + (size_t)y * fb_stride);
        const int by = (y & 3) << 2;
        for (int x = from; x < to; x++) {
            uint32_t c = src[x];
            int cell = by | (x & 3);
            row[x] = (uint16_t)(lut_r[cell][(c >> 16) & 0xFF] |
                                lut_g[cell][(c >> 8) & 0xFF] |
                                lut_b[cell][c & 0xFF]);
        }
        changed = 1;
    }
    if (!changed)
        return;
    /* The mode is fixed while the player owns the panel. If the pan fails,
     * repaint everything on the next present. */
    if (ioctl(fb_fd, FBIOPAN_DISPLAY, &panel_var) != 0)
        gfx_invalidate();
}
#else
int gfx_open_device(const char *path)
{
    (void)path;
    return -1;
}

void gfx_present(void) {}
void gfx_invalidate(void) {}
#endif

void gfx_close(void)
{
#ifdef PLAYER_DEVICE
    gfx_invalidate();
    if (fb_fd >= 0) {
        munmap(fb, fb_len);
        close(fb_fd);
    }
#endif
    fb = NULL;
    fb_fd = -1;
    free(buf);
    buf = NULL;
    W = H = 0;
}

int gfx_width(void) { return W; }
int gfx_height(void) { return H; }

/* ---- pixels ---- */

/* 4x4 ordered dither, so gradients do not band on the 16-bit panel. */

static inline unsigned dither(unsigned v, unsigned bits, int x, int y)
{
    unsigned step = 1u << (8 - bits);
    unsigned add = bayer[y & 3][x & 3] * step / 16;
    v += add;
    return (v > 255 ? 255 : v) >> (8 - bits);
}

/* Text clip: glyph pixels outside [clip_x0, clip_x1) are not drawn. */
static int clip_x0 = 0, clip_x1 = 1 << 30;

void gfx_text_clip(int x0, int x1)
{
    clip_x0 = x0;
    clip_x1 = x1;
}

void gfx_text_noclip(void)
{
    clip_x0 = 0;
    clip_x1 = 1 << 30;
}

static inline void put(int x, int y, uint32_t c)
{
    if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H)
        buf[(size_t)y * W + x] = c;
}

/* Blends c over the pixel with coverage a (0..255). */
static inline void blend(int x, int y, uint32_t c, unsigned a)
{
    if ((unsigned)x >= (unsigned)W || (unsigned)y >= (unsigned)H || a == 0)
        return;
    uint32_t *p = &buf[(size_t)y * W + x];
    if (a >= 255) {
        *p = c;
        return;
    }
    uint32_t d = *p;
    unsigned r = (((c >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * (255 - a)) / 255;
    unsigned g = (((c >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * (255 - a)) / 255;
    unsigned b = ((c & 0xFF) * a + (d & 0xFF) * (255 - a)) / 255;
    *p = r << 16 | g << 8 | b;
}

void gfx_rect(int x, int y, int w, int h, uint32_t c)
{
    if (!buf)
        return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
    if (x1 <= x0 || y1 <= y0)
        return;
    uint32_t *first = buf + (size_t)y0 * W + x0, *p = first;
    for (uint32_t *e = first + (x1 - x0); p < e; p++)
        *p = c;
    if (x1 - x0 < 8) {                 /* narrow: a copy costs more than the pixels */
        for (int yy = y0 + 1; yy < y1; yy++) {
            p = buf + (size_t)yy * W + x0;
            for (uint32_t *e = p + (x1 - x0); p < e; p++)
                *p = c;
        }
        return;
    }
    for (int yy = y0 + 1; yy < y1; yy++)
        memcpy(buf + (size_t)yy * W + x0, first, (size_t)(x1 - x0) * sizeof *first);
}

static int mark[5], marked;

void gfx_mark(int x, int y, int w, int h, int kind)
{
    const int m[5] = {x, y, w, h, kind};
    memcpy(mark, m, sizeof mark);
    marked = 1;
}

int gfx_marked(int out[5])
{
    memcpy(out, mark, sizeof mark);
    return marked;
}

void gfx_mark_clear(void) { marked = 0; }

void gfx_recolour(int x, int y, int w, int h, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    if (!buf)
        return;
    int ch[4][3], sq = 0;
    const uint32_t v[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++)
            ch[i][k] = (int)(v[i] >> (16 - 8 * k) & 0xFF);
    for (int k = 0; k < 3; k++)
        sq += (ch[1][k] - ch[0][k]) * (ch[1][k] - ch[0][k]);
    if (!sq)
        return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
    uint32_t last = ~0u, put = 0;      /* runs of one colour are most of a row */
    for (int yy = y0; yy < y1; yy++)
        for (uint32_t *p = buf + (size_t)yy * W + x0, *e = p + (x1 - x0); p < e; p++) {
            if (*p != last) {
                int t = 0;
                last = *p;
                for (int k = 0; k < 3; k++)
                    t += ((int)(last >> (16 - 8 * k) & 0xFF) - ch[0][k]) * (ch[1][k] - ch[0][k]);
                t = t <= 0 ? 0 : t >= sq ? 256 : (int)((int64_t)t * 256 / sq);
                put = 0;
                for (int k = 0; k < 3; k++)
                    put = put << 8 | (uint32_t)(ch[2][k] + (ch[3][k] - ch[2][k]) * t / 256);
            }
            *p = put;
        }
}

void gfx_shift(int y0, int y1, int dx, uint32_t c)
{
    int n = dx < 0 ? -dx : dx;
    if (!buf || !n || n >= W || y0 < 0 || y1 > H)
        return;
    for (int y = y0; y < y1; y++) {
        uint32_t *l = buf + (size_t)y * W;
        memmove(dx > 0 ? l + n : l, dx > 0 ? l : l + n, (size_t)(W - n) * sizeof *l);
    }
    gfx_rect(dx > 0 ? 0 : W - n, y0, n, y1 - y0, c);
}

void gfx_dim(int x, int y, int w, int h)
{
    if (!buf)
        return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
    const int dark = ui_theme_accent != 0;
    uint32_t last = ~0u, out = 0;      /* runs of one colour are most of a row */
    for (int yy = y0; yy < y1; yy++)
        for (uint32_t *p = buf + (size_t)yy * W + x0, *e = p + (x1 - x0); p < e; p++) {
            uint32_t c = *p;
            if (c != last) {
                last = c;
                if (dark) {            /* 3/8 of its light */
                    out = ((c >> 2) & 0x3F3F3F) + ((c >> 3) & 0x1F1F1F);
                } else {               /* paper: all of it moves towards one warm grey, ink too */
                    unsigned r = 168 + ((c >> 16 & 0xFF) * 56 >> 8), g = 160 + ((c >> 8 & 0xFF) * 56 >> 8),
                             b = 150 + ((c & 0xFF) * 56 >> 8);
                    out = (r & 0xF8) << 16 | (g & 0xFC) << 8 | (b & 0xF8);
                }
            }
            *p = out;
        }
}

void gfx_blit(int x, int y, int w, int h, const uint32_t *px)
{
    if (!buf || !px)
        return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++)
            buf[(size_t)yy * W + xx] = px[(size_t)(yy - y) * w + (xx - x)] & 0xFFFFFF;
}

void gfx_clear(uint32_t c)
{
    gfx_rect(0, 0, W, H, c);
}

/* Coverage of pixel (px, py) by a disc at (cx, cy) of radius r, 0..255. */
static unsigned disc_cov(float px, float py, float cx, float cy, float r)
{
    float dx = px + 0.5f - cx, dy = py + 0.5f - cy;
    float d = sqrtf(dx * dx + dy * dy);
    float cov = r + 0.5f - d;
    if (cov <= 0)
        return 0;
    if (cov >= 1)
        return 255;
    return (unsigned)(cov * 255);
}

static uint32_t mix(uint32_t a, uint32_t b, int num, int den)
{
    if (den <= 0)
        return a;
    unsigned r = (((a >> 16) & 0xFF) * (den - num) + ((b >> 16) & 0xFF) * num) / den;
    unsigned g = (((a >> 8) & 0xFF) * (den - num) + ((b >> 8) & 0xFF) * num) / den;
    unsigned bl_ = ((a & 0xFF) * (den - num) + (b & 0xFF) * num) / den;
    return r << 16 | g << 8 | bl_;
}

void gfx_round_gradient(int x, int y, int w, int h, int r, uint32_t top, uint32_t bottom)
{
    if (!buf || w <= 0 || h <= 0)
        return;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int yy = 0; yy < h; yy++) {
        uint32_t c = top == bottom ? top : mix(top, bottom, yy, h - 1);
        int round = yy < r || yy >= h - r;
        gfx_rect(x + (round ? r : 0), y + yy, w - (round ? 2 * r : 0), 1, c);
        for (int xx = 0; round && xx < w; xx += xx == r - 1 ? w - 2 * r + 1 : 1) {
            float cx = -1, cy = -1;
            if (xx < r) cx = (float)r;
            else if (xx >= w - r) cx = (float)(w - r);
            if (yy < r) cy = (float)r;
            else if (yy >= h - r) cy = (float)(h - r);
            if (cx >= 0 && cy >= 0)
                blend(x + xx, y + yy, c, disc_cov((float)xx, (float)yy, cx, cy, (float)r));
        }
    }
}

void gfx_round_rect(int x, int y, int w, int h, int r, uint32_t c)
{
    gfx_round_gradient(x, y, w, h, r, c, c);
}

void gfx_circle(int cx, int cy, int r, uint32_t c)
{
    for (int y = cy - r - 1; y <= cy + r + 1; y++)
        for (int x = cx - r - 1; x <= cx + r + 1; x++)
            blend(x, y, c, disc_cov((float)x, (float)y, cx + 0.5f, cy + 0.5f, (float)r));
}

static float edge(float ax, float ay, float bx, float by, float px, float py)
{
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
{
    if (edge(x0, y0, x1, y1, x2, y2) < 0) {   /* make the winding positive */
        float tx = x1, ty = y1;
        x1 = x2; y1 = y2; x2 = tx; y2 = ty;
    }
    int minx = (int)floorf(fminf(x0, fminf(x1, x2))), maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
    int miny = (int)floorf(fminf(y0, fminf(y1, y2))), maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            int hits = 0;   /* 4x4 samples per pixel */
            for (int sy = 0; sy < 4; sy++) {
                for (int sx = 0; sx < 4; sx++) {
                    float px = x + (sx + 0.5f) / 4, py = y + (sy + 0.5f) / 4;
                    if (edge(x0, y0, x1, y1, px, py) >= 0 && edge(x1, y1, x2, y2, px, py) >= 0 &&
                        edge(x2, y2, x0, y0, px, py) >= 0)
                        hits++;
                }
            }
            blend(x, y, c, (unsigned)hits * 255 / 16);
        }
    }
}

void gfx_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
              uint32_t c)
{
    if (edge(x0, y0, x1, y1, x2, y2) < 0) {   /* make the winding positive */
        float tx = x1, ty = y1;
        x1 = x3; y1 = y3; x3 = tx; y3 = ty;
    }
    int minx = (int)floorf(fminf(fminf(x0, x1), fminf(x2, x3)));
    int maxx = (int)ceilf(fmaxf(fmaxf(x0, x1), fmaxf(x2, x3)));
    int miny = (int)floorf(fminf(fminf(y0, y1), fminf(y2, y3)));
    int maxy = (int)ceilf(fmaxf(fmaxf(y0, y1), fmaxf(y2, y3)));
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            int hits = 0;   /* 4x4 samples per pixel */
            for (int sy = 0; sy < 4; sy++) {
                for (int sx = 0; sx < 4; sx++) {
                    float px = x + (sx + 0.5f) / 4, py = y + (sy + 0.5f) / 4;
                    if (edge(x0, y0, x1, y1, px, py) >= 0 && edge(x1, y1, x2, y2, px, py) >= 0 &&
                        edge(x2, y2, x3, y3, px, py) >= 0 && edge(x3, y3, x0, y0, px, py) >= 0)
                        hits++;
                }
            }
            blend(x, y, c, (unsigned)hits * 255 / 16);
        }
    }
}

/* ---- text ---- */

/* Decodes one UTF-8 sequence; bad bytes give U+FFFD and advance by one. */
static int32_t utf8_next(const char **ps)
{
    const unsigned char *s = (const unsigned char *)*ps;
    int32_t cp;
    int n;
    if (s[0] < 0x80) { cp = s[0]; n = 1; }
    else if ((s[0] & 0xE0) == 0xC0) { cp = s[0] & 0x1F; n = 2; }
    else if ((s[0] & 0xF0) == 0xE0) { cp = s[0] & 0x0F; n = 3; }
    else if ((s[0] & 0xF8) == 0xF0) { cp = s[0] & 0x07; n = 4; }
    else { *ps += 1; return 0xFFFD; }
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *ps += 1; return 0xFFFD; }
        cp = cp << 6 | (s[i] & 0x3F);
    }
    *ps += n;
    return cp;
}

void gfx_utf8_trim_tail(char *s)
{
    size_t n = strlen(s), i = n, cont = 0;
    while (i > 0 && cont < 4 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) {
        i--;
        cont++;
    }
    if (i == 0)
        return;
    unsigned char lead = (unsigned char)s[i - 1];
    size_t need = lead < 0x80 ? 0 : (lead & 0xE0) == 0xC0 ? 1 : (lead & 0xF0) == 0xE0 ? 2 :
                  (lead & 0xF8) == 0xF0 ? 3 : cont;
    if (lead >= 0x80 && cont < need)
        s[i - 1] = '\0';
}

char *gfx_utf8_prefix(char *dst, size_t cap, const char *src, size_t max_bytes)
{
    if (!cap)
        return dst;
    size_t n = strlen(src);
    if (n > max_bytes)
        n = max_bytes;
    if (n > cap - 1)
        n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
    if (src[n])
        gfx_utf8_trim_tail(dst);
    return dst;
}

/* Combining marks, and Hangul vowel/final jamo (macOS splits syllables). */
static int is_mark(int32_t cp)
{
    return (cp >= 0x300 && cp <= 0x36F) || (cp >= 0x1161 && cp <= 0x1175) ||
           (cp >= 0x11A8 && cp <= 0x11C2);
}

static int32_t compose(int32_t base, int32_t mark)
{
    /* Hangul: leading + vowel, then syllable + final (Unicode 3.12). */
    if (base >= 0x1100 && base <= 0x1112 && mark >= 0x1161 && mark <= 0x1175)
        return 0xAC00 + ((base - 0x1100) * 21 + (mark - 0x1161)) * 28;
    if (base >= 0xAC00 && base <= 0xD7A3 && (base - 0xAC00) % 28 == 0 && mark >= 0x11A8 &&
        mark <= 0x11C2)
        return base + (mark - 0x11A7);
    int lo = 0, hi = font_npairs - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        const font_pair_t *p = &font_pairs[m];
        if (p->base == base && p->mark == mark)
            return p->composed;
        if (p->base < base || (p->base == base && p->mark < mark))
            lo = m + 1;
        else
            hi = m - 1;
    }
    return -1;
}

static const font_glyph_t *glyph(const font_t *f, int32_t cp)
{
    int lo = 0, hi = f->count - 1;
    if (cp >= 0x20 && cp - 0x20 <= hi && f->glyphs[cp - 0x20].cp == cp)
        return &f->glyphs[cp - 0x20];  /* plain letters come first, without a gap */
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (f->glyphs[m].cp == cp)
            return &f->glyphs[m];
        if (f->glyphs[m].cp < cp)
            lo = m + 1;
        else
            hi = m - 1;
    }
    return NULL;
}

/* Reads the next character to show: composes following combining marks into
 * it where the font has the result, and drops marks it cannot show. */
static int32_t next_char(const char **ps)
{
    int32_t cp = utf8_next(ps);
    for (;;) {
        const char *peek = *ps;
        if (!*peek)
            break;
        int32_t m = utf8_next(&peek);
        if (!is_mark(m))
            break;
        int32_t c = compose(cp, m);
        if (c >= 0)
            cp = c;
        *ps = peek;
    }
    return cp;
}

/* The glyph for cp from f or its fallback faces (*pf: the face it came
 * from), else '?' from f. */
static const font_glyph_t *find(const font_t *f, int32_t cp, const font_t **pf)
{
    for (const font_t *t = f; t; t = t->fallback) {
        const font_glyph_t *g = glyph(t, cp);
        if (g) {
            *pf = t;
            return g;
        }
    }
    *pf = f;
    return glyph(f, '?');
}

static void draw_glyph(const font_t *f, const font_glyph_t *g, int x, int y, uint32_t c)
{
    const uint8_t *bits = f->bits + g->off;
    int rowbytes = (g->w + 7) / 8, gx = x + g->xoff, gy = y + g->yoff;
    int x0 = clip_x0 > 0 ? clip_x0 : 0, x1 = clip_x1 < W ? clip_x1 : W;
    int from = x0 > gx ? x0 - gx : 0, to = x1 - gx < g->w ? x1 - gx : g->w;
    for (int r = gy < 0 ? -gy : 0; r < g->h && gy + r < H; r++) {
        const uint8_t *b = bits + r * rowbytes;
        uint32_t *row = buf + (size_t)(gy + r) * W;
        for (int i = from; i < to; i++) {
            if (!(i & 7) && !b[i >> 3]) {      /* eight empty ones at once */
                i += 7;
                continue;
            }
            if (b[i >> 3] & (0x80 >> (i & 7)))
                row[gx + i] = c;
        }
    }
}

int gfx_text_width(const font_t *f, const char *s)
{
    int w = 0;
    while (*s) {
        const font_t *gf;
        const font_glyph_t *g = find(f, next_char(&s), &gf);
        if (g)
            w += g->adv;
    }
    return w;
}

int gfx_text_ink(const font_t *f, const char *s)
{
    int w = 0, ink = 0;
    while (*s) {
        const font_t *gf;
        const font_glyph_t *g = find(f, next_char(&s), &gf);
        if (!g)
            continue;
        if (g->w)
            ink = w + g->xoff + g->w;
        w += g->adv;
    }
    return ink;
}

int gfx_text_fit(const font_t *f, const char *s, int max_w)
{
    const char *start = s, *last_space = NULL;
    int w = 0;
    while (*s) {
        const char *before = s;
        int32_t cp = next_char(&s);
        const font_t *gf;
        const font_glyph_t *g = find(f, cp, &gf);
        int adv = g ? g->adv : 0;
        if (g && w + g->xoff + g->w > max_w) {
            if (last_space && last_space > start)
                return (int)(last_space - start);
            return (int)(before - start);
        }
        if (cp == ' ')
            last_space = before;
        w += adv;
    }
    return (int)(s - start);
}

int gfx_text(const font_t *f, int x, int y, const char *s, uint32_t c, int max_w)
{
    const font_t *ef;
    const font_glyph_t *ell = find(f, 0x2026, &ef);
    if (ell && ef == f && glyph(f, 0x2026) == NULL)
        ell = NULL;   /* find() gave '?': no ellipsis in any face */
    int cut_w = -1;   /* stop drawing past this width and add the ellipsis */
    if (max_w > 0 && gfx_text_ink(f, s) > max_w)
        cut_w = max_w - (ell ? ell->adv : 0);
    int x0 = x;
    while (*s) {
        const font_t *gf;
        const font_glyph_t *g = find(f, next_char(&s), &gf);
        if (!g)
            continue;
        if (cut_w >= 0 && x - x0 + g->adv > cut_w)
            break;
        draw_glyph(gf, g, x, y, c);
        x += g->adv;
    }
    if (cut_w >= 0 && ell) {
        draw_glyph(ef, ell, x, y, c);
        x += ell->adv;
    }
    return x;
}

/* w x h bytes, not 0 is ink, drawn at twice the size with the steps of slanted
 * and round lines filled in (Scale2x), so they do not look like blocks. */
void gfx_mask4x(const uint8_t *px, int w, int h, int x, int y, uint32_t c)
{
    static uint8_t big[64 * 64];
    if (w > 32 || h > 32)
        return;
    memset(big, 0, sizeof big);
#define AT(i, j) ((i) >= 0 && (i) < w && (j) >= 0 && (j) < h && px[(j) * w + (i)])
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int p = AT(i, j), a = AT(i, j - 1), b = AT(i + 1, j), l = AT(i - 1, j), d = AT(i, j + 1);
            uint8_t *o = big + j * 2 * w * 2 + i * 2;
            o[0] = (uint8_t)(l == a && l != d && a != b ? a : p);
            o[1] = (uint8_t)(a == b && a != l && b != d ? b : p);
            o[w * 2] = (uint8_t)(d == l && d != b && l != a ? l : p);
            o[w * 2 + 1] = (uint8_t)(b == d && b != a && d != l ? d : p);
        }
#undef AT
    gfx_mask2x(big, w * 2, h * 2, x, y, c);
}

void gfx_mask2x(const uint8_t *px, int w, int h, int x, int y, uint32_t c)
{
#define AT(i, j) ((i) >= 0 && (i) < w && (j) >= 0 && (j) < h && px[(j) * w + (i)])
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int p = AT(i, j), a = AT(i, j - 1), b = AT(i + 1, j), l = AT(i - 1, j), d = AT(i, j + 1);
            int q[4] = {p, p, p, p};
            if (l == a && l != d && a != b)
                q[0] = a;
            if (a == b && a != l && b != d)
                q[1] = b;
            if (d == l && d != b && l != a)
                q[2] = l;
            if (b == d && b != a && d != l)
                q[3] = d;
            for (int k = 0; k < 4; k++)
                if (q[k])
                    put(x + i * 2 + (k & 1), y + j * 2 + (k >> 1), c);
        }
#undef AT
}

int gfx_text_scaled(const font_t *f, int x, int y, const char *s, uint32_t c, int scale)
{
    while (*s) {
        const font_t *gf;
        const font_glyph_t *g = find(f, next_char(&s), &gf);
        if (!g)
            continue;
        const uint8_t *bits = gf->bits + g->off;
        int rowbytes = (g->w + 7) / 8;
        uint8_t px[32 * 32];
        int smooth = scale == 2 && g->w <= 32 && g->h <= 32;
        for (int r = 0; r < g->h; r++)
            for (int i = 0; i < g->w; i++) {
                int on = (bits[r * rowbytes + i / 8] & (0x80 >> (i & 7))) != 0;
                if (smooth)
                    px[r * g->w + i] = (uint8_t)on;
                else if (on)
                    gfx_rect(x + (g->xoff + i) * scale, y + (g->yoff + r) * scale, scale, scale, c);
            }
        if (smooth)
            gfx_mask2x(px, g->w, g->h, x + g->xoff * 2, y + g->yoff * 2, c);
        x += g->adv * scale;
    }
    return x;
}

int gfx_dump_raw(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    for (size_t i = 0; i < (size_t)W * H; i++) {
        uint32_t c = buf[i];
        int x = (int)(i % W), y = (int)(i / W);
        uint16_t v = (uint16_t)(dither((c >> 16) & 0xFF, 5, x, y) << 11 |
                                dither((c >> 8) & 0xFF, 6, x, y) << 5 | dither(c & 0xFF, 5, x, y));
        unsigned char b[2] = {(unsigned char)(v & 0xFF), (unsigned char)(v >> 8)};
        if (fwrite(b, 1, 2, f) != 2) {
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    return 0;
}
