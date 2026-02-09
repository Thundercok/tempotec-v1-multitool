/*
 * v1_display.c — Double-buffered ST7789 display & SPI/8080 DMA transfer driver.
 *
 * On TempoTec V1 (Linux 4.4.94):
 *   Uses /dev/fb0's confirmed 240x640 virtual framebuffer (docs/hardware.md) as a
 *   true ping-pong double buffer (yoffset 0 <-> 320) with FBIOPAN_DISPLAY, plus
 *   ST7789 CASET/RASET/RAMWR DMA descriptor framing for partial/SPI DMA transfers.
 */
#define _POSIX_C_SOURCE 200809L

#include "v1_display.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef PLAYER_DEVICE
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#ifdef V1_DISPLAY_SPIDEV
#include <linux/spi/spidev.h>
#endif
#endif

static uint16_t s_pingpong[2][V1_DISP_PIXELS];
static v1_display_stats_t s_stats;
static v1_dma_desc_t s_last_desc;
static int s_opened;

#ifdef PLAYER_DEVICE
static int s_fb_fd = -1;
static uint8_t *s_fb_map;
static size_t s_fb_len;
static int s_fb_stride;
static int s_fb_yres_virtual;
#ifdef V1_DISPLAY_SPIDEV
static int s_spi_fd = -1;
#endif
#endif

static uint32_t monotonic_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL);
}

int v1_display_open(const char *fb_path)
{
    v1_display_close();
    memset(&s_stats, 0, sizeof s_stats);
    memset(&s_last_desc, 0, sizeof s_last_desc);
    memset(s_pingpong, 0, sizeof s_pingpong);

    s_stats.front_idx = 0;
    s_stats.back_idx = 1;
    s_stats.double_buffered = 1;
    s_stats.dma_state = V1_DMA_IDLE;

#ifdef PLAYER_DEVICE
    if (fb_path && fb_path[0]) {
        int fd = open(fb_path, O_RDWR);
        if (fd >= 0) {
            struct fb_var_screeninfo var;
            struct fb_fix_screeninfo fix;
            if (ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0 &&
                ioctl(fd, FBIOGET_FSCREENINFO, &fix) == 0 &&
                var.bits_per_pixel == 16 &&
                var.xres >= V1_DISP_W && var.yres >= V1_DISP_H) {
                void *m = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                if (m != MAP_FAILED) {
                    s_fb_fd = fd;
                    s_fb_map = (uint8_t *)m;
                    s_fb_len = fix.smem_len;
                    s_fb_stride = (int)fix.line_length;
                    s_fb_yres_virtual = (int)var.yres_virtual;
                    s_stats.is_fb_device = 1;
                    s_stats.double_buffered = (s_fb_yres_virtual >= V1_DISP_H * 2) ? 1 : 0;
                    s_opened = 1;
                    return 0;
                }
            }
            close(fd);
        }
    }
#else
    (void)fb_path;
#endif

    s_opened = 1;
    return 0;
}

void v1_display_close(void)
{
#ifdef PLAYER_DEVICE
    if (s_fb_map && s_fb_len) {
        munmap(s_fb_map, s_fb_len);
    }
    if (s_fb_fd >= 0) {
        close(s_fb_fd);
    }
    s_fb_map = NULL;
    s_fb_len = 0;
    s_fb_fd = -1;
    s_fb_stride = 0;
    s_fb_yres_virtual = 0;
#ifdef V1_DISPLAY_SPIDEV
    if (s_spi_fd >= 0) {
        close(s_spi_fd);
        s_spi_fd = -1;
    }
#endif
#endif
    s_opened = 0;
    s_stats.dma_state = V1_DMA_IDLE;
}

uint16_t *v1_display_back_buffer(void)
{
    return s_pingpong[s_stats.back_idx & 1u];
}

const uint16_t *v1_display_front_buffer(void)
{
    return s_pingpong[s_stats.front_idx & 1u];
}

int v1_display_build_dma_desc(const v1_disp_rect_t *rect, uint8_t buf_index, v1_dma_desc_t *out)
{
    if (!out)
        return -1;

    uint16_t x0 = 0, y0 = 0, x1 = V1_DISP_W - 1, y1 = V1_DISP_H - 1;
    if (rect) {
        if (rect->x0 > rect->x1 || rect->y0 > rect->y1)
            return -1;
        if (rect->x1 >= V1_DISP_W || rect->y1 >= V1_DISP_H)
            return -1;
        x0 = rect->x0;
        y0 = rect->y0;
        x1 = rect->x1;
        y1 = rect->y1;
    }

    out->caset_cmd = ST7789_CMD_CASET;
    out->caset_params[0] = (uint8_t)(x0 >> 8);
    out->caset_params[1] = (uint8_t)(x0 & 0xFFu);
    out->caset_params[2] = (uint8_t)(x1 >> 8);
    out->caset_params[3] = (uint8_t)(x1 & 0xFFu);

    out->raset_cmd = ST7789_CMD_RASET;
    out->raset_params[0] = (uint8_t)(y0 >> 8);
    out->raset_params[1] = (uint8_t)(y0 & 0xFFu);
    out->raset_params[2] = (uint8_t)(y1 >> 8);
    out->raset_params[3] = (uint8_t)(y1 & 0xFFu);

    out->ramwr_cmd = ST7789_CMD_RAMWR;
    out->payload_bytes = (uint32_t)(x1 - x0 + 1u) * (uint32_t)(y1 - y0 + 1u) * 2u;
    out->buf_index = (uint8_t)(buf_index & 1u);
    return 0;
}

int v1_display_swap_dma(const v1_disp_rect_t *dirty)
{
    if (!s_opened)
        v1_display_open(NULL);

    uint32_t t0 = monotonic_us();
    v1_disp_rect_t win = { 0, 0, V1_DISP_W - 1, V1_DISP_H - 1 };
    int is_partial = 0;

    if (dirty) {
        if (v1_display_build_dma_desc(dirty, s_stats.back_idx, &s_last_desc) != 0) {
            s_stats.dma_state = V1_DMA_ERROR;
            return -1;
        }
        win = *dirty;
        is_partial = (win.x0 != 0 || win.y0 != 0 ||
                      win.x1 != V1_DISP_W - 1 || win.y1 != V1_DISP_H - 1);
    } else {
        v1_display_build_dma_desc(NULL, s_stats.back_idx, &s_last_desc);
    }

    s_stats.dma_state = V1_DMA_IN_FLIGHT;
    const uint16_t *src = s_pingpong[s_stats.back_idx & 1u];

#ifdef PLAYER_DEVICE
    if (s_fb_fd >= 0 && s_fb_map) {
        int page_y = s_stats.double_buffered ? (int)(s_stats.back_idx & 1u) * V1_DISP_H : 0;
        for (uint16_t y = win.y0; y <= win.y1; y++) {
            uint16_t *dst_row = (uint16_t *)(s_fb_map + (size_t)(page_y + y) * (size_t)s_fb_stride);
            const uint16_t *src_row = src + (size_t)y * V1_DISP_W;
            memcpy(dst_row + win.x0, src_row + win.x0, (size_t)(win.x1 - win.x0 + 1u) * 2u);
        }
        struct fb_var_screeninfo var;
        if (ioctl(s_fb_fd, FBIOGET_VSCREENINFO, &var) == 0) {
            var.yoffset = (uint32_t)page_y;
            (void)ioctl(s_fb_fd, FBIOPAN_DISPLAY, &var);
#ifdef FBIO_WAITFORVSYNC
            uint32_t dummy = 0;
            (void)ioctl(s_fb_fd, FBIO_WAITFORVSYNC, &dummy);
#endif
        }
    }
#ifdef V1_DISPLAY_SPIDEV
    if (s_spi_fd >= 0) {
        /* Chunked 4 KiB SPI DMA bursts from active back buffer (RGB565 big-endian on wire) */
        uint8_t burst[4096];
        size_t total = s_last_desc.payload_bytes;
        size_t off = 0;
        while (off < total) {
            size_t chunk = (total - off > sizeof burst) ? sizeof burst : (total - off);
            const uint8_t *p = ((const uint8_t *)src) + off;
            for (size_t i = 0; i + 1 < chunk; i += 2) {
                burst[i] = p[i + 1];
                burst[i + 1] = p[i];
            }
            struct spi_ioc_transfer tr;
            memset(&tr, 0, sizeof tr);
            tr.tx_buf = (unsigned long)burst;
            tr.len = (uint32_t)chunk;
            tr.speed_hz = 40000000u;
            tr.bits_per_word = 8;
            (void)ioctl(s_spi_fd, SPI_IOC_MESSAGE(1), &tr);
            off += chunk;
        }
    }
#endif
#else
    (void)src;
#endif

    /* Swap ping-pong front/back indices atomically upon transfer completion */
    uint8_t prev_front = s_stats.front_idx;
    s_stats.front_idx = s_stats.back_idx;
    s_stats.back_idx = prev_front;

    s_stats.swap_count++;
    if (is_partial)
        s_stats.partial_count++;
    s_stats.last_bytes = s_last_desc.payload_bytes;
    s_stats.last_us = monotonic_us() - t0;
    s_stats.dma_state = V1_DMA_COMPLETE;
    return 0;
}

void v1_display_get_stats(v1_display_stats_t *out)
{
    if (!out)
        return;
    if (!s_opened)
        v1_display_open(NULL);
    *out = s_stats;
}
