/* Bitmap fonts, made by tools/gen_font.py from BDF. */
#ifndef PLAYER_FONT_DATA_H
#define PLAYER_FONT_DATA_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int32_t cp;          /* Unicode code point; the table is sorted by it */
    int8_t adv;          /* pen advance in pixels */
    int8_t xoff, yoff;   /* box from the pen; yoff from the baseline to the top row */
    int8_t w, h;         /* box size */
    int32_t off;         /* into bits: 1 bit a pixel, MSB first, rows padded to a byte */
} font_glyph_t;

typedef struct font {
    int ascent, descent;
    int count;
    const font_glyph_t *glyphs;
    const uint8_t *bits;
    const struct font *fallback;   /* draws the characters this face lacks */
} font_t;

typedef struct {
    int32_t base, mark, composed;   /* sorted by base, then mark */
} font_pair_t;

extern const font_t font_f18;   /* 18-Fixed: last fallback, wide CJK coverage */
extern const font_t font_g11;   /* Galmuri11: list rows */
extern const font_t font_g11b;  /* Galmuri11 Bold: titles */
extern const font_t font_g9;    /* Galmuri9: second lines, labels */
extern const font_t font_g7;    /* Galmuri7: tiny tags, Latin only */
extern const font_pair_t font_pairs[];
extern const int font_npairs;

#endif
