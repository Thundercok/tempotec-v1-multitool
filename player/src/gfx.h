/* Drawing on the V1 screen (/dev/fb0), or on a memory buffer for host tests.
 * Everything is drawn into a buffer in RAM; gfx_present() copies it to the
 * panel in one go, so a repaint never shows half-drawn frames. */
#ifndef PLAYER_GFX_H
#define PLAYER_GFX_H

#include <stdint.h>

#include "font_data.h"

/* Colours are 0xRRGGBB everywhere; they are packed for the panel internally. */
#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

int gfx_open_device(const char *path);   /* device build only */
int gfx_open_memory(int w, int h);       /* host tests: draws into RAM */
void gfx_close(void);
/* Shows the drawn frame on the panel. The panel only updates on a pan (as
 * Rockbox does); drawing alone leaves the old picture on screen. */
void gfx_present(void);
/* Forget what the panel shows, so the next present repaints every row. */
void gfx_invalidate(void);

int gfx_width(void);
int gfx_height(void);

void gfx_clear(uint32_t rgb);
void gfx_rect(int x, int y, int w, int h, uint32_t rgb);
/* Moves the rows y0 to y1 - 1 sideways; what comes free is `c`. */
void gfx_mark(int x, int y, int w, int h, int kind);     /* what is marked on this page; the last counts */
int gfx_marked(int out[5]);            /* x, y, w, h, kind; 0: nothing is */
void gfx_mark_clear(void);
/* Every pixel between the colours a and b becomes the same step between c and d. */
void gfx_recolour(int x, int y, int w, int h, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
void gfx_shift(int y0, int y1, int dx, uint32_t c);
void gfx_dim(int x, int y, int w, int h);   /* what is there steps back, behind a menu */
/* Copies w x h pixels (0xRRGGBB, row by row) to x, y; clipped to the screen. */
void gfx_blit(int x, int y, int w, int h, const uint32_t *px);
/* Filled rectangle with anti-aliased corners of radius r. */
void gfx_round_rect(int x, int y, int w, int h, int r, uint32_t rgb);
/* Filled anti-aliased circle centred on (cx, cy). */
void gfx_circle(int cx, int cy, int r, uint32_t rgb);
/* Filled triangle (anti-aliased edges), corners in pixel units. */
void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgb);
/* Filled convex quad (single-pass 4x4 anti-aliased edges, zero internal seam). */
void gfx_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
              uint32_t rgb);
/* Vertical gradient from top to bottom colour, rounded corners of radius r. */
void gfx_round_gradient(int x, int y, int w, int h, int r, uint32_t top, uint32_t bottom);

/* UTF-8 text. y is the baseline. Text wider than max_w (if > 0) is cut and
 * ends in an ellipsis. Returns the x after the text. */
int gfx_text(const font_t *f, int x, int y, const char *s, uint32_t rgb, int max_w);
/* Text pixels left of x0 or from x1 on are not drawn (scrolling titles),
 * until gfx_text_noclip(). Only text is clipped. */
void gfx_text_clip(int x0, int x1);
void gfx_text_noclip(void);
/* A picture of w x h bytes (not 0 is ink) at twice its size, steps smoothed. */
void gfx_mask4x(const uint8_t *px, int w, int h, int x, int y, uint32_t c);     /* smoothed twice */
void gfx_mask2x(const uint8_t *px, int w, int h, int x, int y, uint32_t rgb);
/* Larger text: twice the size is smoothed, more is in scale x scale blocks. */
int gfx_text_scaled(const font_t *f, int x, int y, const char *s, uint32_t rgb, int scale);
/* Width in pixels that gfx_text would use (without max_w). */
int gfx_text_width(const font_t *f, const char *s);
/* The same without the gap after the last letter: what has to fit. */
int gfx_text_ink(const font_t *f, const char *s);
/* Byte length of the longest prefix of s (ending on a word boundary when
 * possible) that fits in max_w. For wrapping text over lines. */
int gfx_text_fit(const font_t *f, const char *s, int max_w);

/* Drops an incomplete UTF-8 sequence from the end of s (left by a byte cut
 * such as snprintf into a short buffer), so it does not draw as U+FFFD. */
void gfx_utf8_trim_tail(char *s);

/* Copies at most max_bytes of src (and less than cap) into dst, never ending
 * inside a UTF-8 letter. Returns dst. */
char *gfx_utf8_prefix(char *dst, size_t cap, const char *src, size_t max_bytes);

/* Writes the buffer as raw RGB565 little-endian (host tests only). */
int gfx_dump_raw(const char *path);

#endif
