#include "gfx.h"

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

#include "font5x7.h"

typedef struct {
    uint8_t *base;      /* first visible pixel */
    int w, h, stride;   /* stride in bytes */
    int bpp;            /* bits per pixel: 16 */
    unsigned rl, ro, gl, go, bl, bo; /* channel lengths and offsets */
    size_t len;         /* mapped length */
    int fd;             /* device fd, or -1 */
    int mapped;         /* 1 if base came from mmap, 0 if calloc */
} surface_t;

static surface_t s = {0};

static void set_rgb565_layout(void)
{
    s.bpp = 16;
    s.rl = 5; s.ro = 11;
    s.gl = 6; s.go = 5;
    s.bl = 5; s.bo = 0;
}

int gfx_open_memory(int w, int h)
{
    gfx_close();
    set_rgb565_layout();
    s.w = w;
    s.h = h;
    s.stride = w * 2;
    s.len = (size_t)s.stride * (size_t)h;
    s.base = calloc(1, s.len);
    s.fd = -1;
    s.mapped = 0;
    return s.base ? 0 : -1;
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
        ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 ||
        var.bits_per_pixel != 16) {
        close(fd);
        return -1;
    }
    void *m = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        close(fd);
        return -1;
    }
    s.bpp = 16;
    s.rl = var.red.length;   s.ro = var.red.offset;
    s.gl = var.green.length; s.go = var.green.offset;
    s.bl = var.blue.length;  s.bo = var.blue.offset;
    s.w = (int)var.xres;
    s.h = (int)var.yres;
    s.stride = (int)fix.line_length;
    s.base = m;
    s.len = fix.smem_len;
    s.fd = fd;
    s.mapped = 1;
    return 0;
}
#else
int gfx_open_device(const char *path)
{
    (void)path;
    return -1;
}
#endif

#ifdef PLAYER_DEVICE
void gfx_present(void)
{
    if (s.fd < 0)
        return;
    struct fb_var_screeninfo var;
    if (ioctl(s.fd, FBIOGET_VSCREENINFO, &var) != 0)
        return;
    var.yoffset = 0;
    ioctl(s.fd, FBIOPAN_DISPLAY, &var);
}
#else
void gfx_present(void) {}
#endif

void gfx_close(void)
{
    if (s.mapped) {
#ifdef PLAYER_DEVICE
        munmap(s.base, s.len);
        close(s.fd);
#endif
    } else {
        free(s.base);
    }
    memset(&s, 0, sizeof s);
    s.fd = -1;
}

int gfx_width(void) { return s.w; }
int gfx_height(void) { return s.h; }

uint32_t gfx_pack(unsigned r, unsigned g, unsigned b)
{
    /* Scale each 8-bit channel to the panel's channel width. */
    uint32_t pr = r >> (8 - s.rl);
    uint32_t pg = g >> (8 - s.gl);
    uint32_t pb = b >> (8 - s.bl);
    return (pr << s.ro) | (pg << s.go) | (pb << s.bo);
}

static void put(int x, int y, uint32_t c)
{
    uint16_t *p = (uint16_t *)(s.base + (size_t)y * s.stride + (size_t)x * 2);
    *p = (uint16_t)c;
}

void gfx_rect(int x, int y, int w, int h, uint32_t color)
{
    if (!s.base)
        return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = (x + w > s.w) ? s.w : x + w;
    int y1 = (y + h > s.h) ? s.h : y + h;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++)
            put(xx, yy, color);
}

void gfx_clear(uint32_t color)
{
    gfx_rect(0, 0, s.w, s.h, color);
}

int gfx_text(int x, int y, const char *str, uint32_t color, int scale)
{
    for (const char *c = str; *c; c++) {
        const uint8_t *g = font_glyph(*c);
        for (int col = 0; col < 5; col++) {
            for (int row = 0; row < 7; row++) {
                if (g[col] & (1u << row))
                    gfx_rect(x + col * scale, y + row * scale, scale, scale, color);
            }
        }
        x += 6 * scale;
    }
    return x;
}

int gfx_dump_raw(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    for (int y = 0; y < s.h; y++) {
        size_t n = (size_t)s.w * 2;
        if (fwrite(s.base + (size_t)y * s.stride, 1, n, f) != n) {
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    return 0;
}
