/* Drawing on the V1 screen (/dev/fb0), or on a memory buffer for host tests. */
#ifndef PLAYER_GFX_H
#define PLAYER_GFX_H

#include <stdint.h>

#define GFX_RGB(r, g, b) gfx_pack((r), (g), (b))

int gfx_open_device(const char *path);   /* device build only */
int gfx_open_memory(int w, int h);       /* host tests: draws into RAM */
void gfx_close(void);
/* Shows the drawn frame on the panel. The panel only updates on a pan (as
 * Rockbox does); drawing alone leaves the old picture on screen. */
void gfx_present(void);

int gfx_width(void);
int gfx_height(void);

uint32_t gfx_pack(unsigned r, unsigned g, unsigned b);
void gfx_clear(uint32_t color);
void gfx_rect(int x, int y, int w, int h, uint32_t color);
/* Draws ASCII text, `scale` times the 5x7 size. Returns the x after the text. */
int gfx_text(int x, int y, const char *s, uint32_t color, int scale);
/* Writes the buffer as raw RGB565 little-endian (host tests only). */
int gfx_dump_raw(const char *path);

#endif
