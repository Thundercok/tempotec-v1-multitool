/*
 * v1_display.h — Double-buffered ST7789 display & DMA transfer driver for TempoTec V1.
 *
 * Supports:
 *   1. Linux /dev/fb0 true ping-pong double buffering (virtual 240x640 -> yoffset 0/320
 *      via FBIOPAN_DISPLAY + optional FBIO_WAITFORVSYNC) on the V1's ST7789 panel.
 *   2. Low-level ST7789 SPI/8080 DMA descriptor & partial window (CASET/RASET/RAMWR)
 *      ping-pong transfer queue for tearing-free async transfers.
 */
#ifndef PLAYER_V1_DISPLAY_H
#define PLAYER_V1_DISPLAY_H

#include <stddef.h>
#include <stdint.h>

#define V1_DISP_W 240
#define V1_DISP_H 320
#define V1_DISP_PIXELS (V1_DISP_W * V1_DISP_H)
#define V1_DISP_FRAME_BYTES (V1_DISP_PIXELS * 2)

/* ST7789 command opcodes */
#define ST7789_CMD_SWRESET 0x01u
#define ST7789_CMD_SLPOUT  0x11u
#define ST7789_CMD_INVON   0x21u
#define ST7789_CMD_DISPON  0x29u
#define ST7789_CMD_CASET   0x2Au
#define ST7789_CMD_RASET   0x2Bu
#define ST7789_CMD_RAMWR   0x2Cu
#define ST7789_CMD_MADCTL  0x36u
#define ST7789_CMD_COLMOD  0x3Au

typedef struct {
    uint16_t x0;
    uint16_t y0;
    uint16_t x1;
    uint16_t y1;
} v1_disp_rect_t;

typedef enum {
    V1_DMA_IDLE = 0,
    V1_DMA_IN_FLIGHT = 1,
    V1_DMA_COMPLETE = 2,
    V1_DMA_ERROR = 3
} v1_dma_state_t;

typedef struct {
    uint8_t  caset_cmd;
    uint8_t  caset_params[4];
    uint8_t  raset_cmd;
    uint8_t  raset_params[4];
    uint8_t  ramwr_cmd;
    uint32_t payload_bytes;
    uint8_t  buf_index;
} v1_dma_desc_t;

typedef struct {
    int            is_fb_device;
    int            double_buffered;
    uint8_t        front_idx;
    uint8_t        back_idx;
    v1_dma_state_t dma_state;
    uint32_t       swap_count;
    uint32_t       partial_count;
    uint32_t       last_bytes;
    uint32_t       last_us;
} v1_display_stats_t;

/* Opens /dev/fb0 (on PLAYER_DEVICE) or RAM ping-pong buffers (on host). Returns 0 on success. */
int v1_display_open(const char *fb_path);
void v1_display_close(void);

/* Returns writable RGB565 back buffer (240x320) while front buffer is being scanned/DMA'd. */
uint16_t *v1_display_back_buffer(void);
const uint16_t *v1_display_front_buffer(void);

/* Encodes ST7789 CASET/RASET/RAMWR DMA transfer descriptor for a dirty window. */
int v1_display_build_dma_desc(const v1_disp_rect_t *rect, uint8_t buf_index, v1_dma_desc_t *out);

/* Submits ping-pong double-buffered DMA transfer (full frame if dirty == NULL). */
int v1_display_swap_dma(const v1_disp_rect_t *dirty);

/* Query current double-buffer / DMA driver telemetry. */
void v1_display_get_stats(v1_display_stats_t *out);

#endif /* PLAYER_V1_DISPLAY_H */
