/* The colours of the four styles, helpers that centre text on its cap height,
 * and the shapes every screen shares, for the 240x320 screen of the V1.
 * Everything is drawn with plain rectangles (gfx_rect) and integers. */
#ifndef PLAYER_UI_THEME_H
#define PLAYER_UI_THEME_H

#include <stdint.h>

#include "font_data.h"
#include "gfx.h"

/* The style, Settings > Style:
 *   0 = Paper        ink on warm paper, one red (the default)
 *   1 = Ice Blue     cobalt, ice cyan and gold on black
 *   2 = Amber Pager  amber on black
 *   3 = Monochrome   white and graphite on black
 * All four draw the same shapes; only these colours differ. Defined in gfx.c. */
extern int ui_theme_accent;
extern int ui_high_contrast;

enum {
    UI_ACCENT_PAPER = 0,
    UI_ACCENT_BLUE = 1,
    UI_ACCENT_AMBER = 2,
    UI_ACCENT_MONO = 3,
    UI_ACCENT_COUNT = 4
};

static inline uint32_t ui_col_pick(uint32_t paper, uint32_t blue, uint32_t amber, uint32_t mono)
{
    switch (ui_theme_accent) {
    case UI_ACCENT_BLUE: return blue;
    case UI_ACCENT_AMBER: return amber;
    case UI_ACCENT_MONO: return mono;
    default: return paper;
    }
}

/* Colours by their job. The paper ones are exact RGB565 values, so the panel
 * shows them flat, without the dither. Text on a filled block takes the colour
 * named for that block: C_FG text on one would vanish in some style. */
/* the ground */
#define C_BG        ui_col_pick(RGB(240, 240, 232), RGB(0x00, 0x00, 0x00), RGB(0x00, 0x00, 0x00), RGB(0x00, 0x00, 0x00))
/* a sunken box */
#define C_WELL      ui_col_pick(RGB(232, 228, 216), RGB(0x05, 0x09, 0x12), RGB(0x0D, 0x08, 0x03), RGB(0x0A, 0x0A, 0x0A))
#define C_CARD      ui_col_pick(RGB(240, 240, 232), RGB(0x06, 0x0B, 0x15), RGB(0x11, 0x0B, 0x04), RGB(0x0D, 0x0D, 0x0D))
/* a sheet over the screen */
#define C_SURF      ui_col_pick(RGB(240, 240, 232), RGB(0x0B, 0x11, 0x1E), RGB(0x18, 0x10, 0x05), RGB(0x14, 0x14, 0x14))
/* the block of the chosen row */
#define C_SURFHI    ui_col_pick(RGB(24, 20, 16), RGB(0x0F, 0x20, 0x44), RGB(0x2B, 0x1A, 0x04), RGB(0x22, 0x22, 0x22))
#define C_HAIR      ui_col_pick(RGB(200, 196, 184), RGB(0x1A, 0x26, 0x3D), RGB(0x33, 0x23, 0x0C), RGB(0x26, 0x26, 0x26))
#define C_GRID      ui_col_pick(RGB(216, 212, 200), RGB(0x10, 0x1A, 0x2C), RGB(0x22, 0x16, 0x07), RGB(0x1A, 0x1A, 0x1A))
#define C_BORDER    ui_col_pick(RGB(120, 112, 96), RGB(0x23, 0x38, 0x62), RGB(0x4D, 0x32, 0x0E), RGB(0x3D, 0x3D, 0x3D))
/* the empty part of a bar */
#define C_TRACK     ui_col_pick(RGB(200, 196, 184), RGB(0x1A, 0x27, 0x40), RGB(0x2E, 0x1F, 0x0B), RGB(0x26, 0x26, 0x26))
/* the full part of a bar, a chosen tab */
#define C_BLUE      ui_col_pick(RGB(24, 20, 16), RGB(0x16, 0x52, 0xFF), RGB(0xD9, 0x77, 0x06), RGB(0xB8, 0xBE, 0xC8))
#define C_BLUE_DARK ui_col_pick(RGB(104, 96, 80), RGB(0x0C, 0x1C, 0x42), RGB(0x3A, 0x22, 0x06), RGB(0x2E, 0x30, 0x36))
/* live figures */
#define C_CYAN      ui_col_pick(RGB(24, 20, 16), RGB(0x38, 0xBD, 0xF8), RGB(0xFB, 0xBF, 0x24), RGB(0xE2, 0xE8, 0xF0))
/* where you are: the bar at a chosen row, progress */
#define C_ACCENT    ui_col_pick(RGB(208, 56, 24), RGB(0x38, 0xBD, 0xF8), RGB(0xFB, 0xBF, 0x24), RGB(0xFF, 0xFF, 0xFF))
/* on, playing, look here */
#define C_GOLD      ui_col_pick(RGB(208, 56, 24), RGB(0xFF, 0xD4, 0x00), RGB(0xFF, 0xB8, 0x00), RGB(0xFF, 0xFF, 0xFF))
#define C_GOLD_GLOW ui_col_pick(RGB(200, 120, 88), RGB(0x94, 0x79, 0x00), RGB(0x9A, 0x5B, 0x00), RGB(0x88, 0x8E, 0x99))
#define C_GOLD_WELL ui_col_pick(RGB(240, 240, 232), RGB(0x1E, 0x18, 0x03), RGB(0x26, 0x15, 0x02), RGB(0x1C, 0x1C, 0x1C))
/* wrong */
#define C_WARN      ui_col_pick(RGB(208, 56, 24), RGB(0xFF, 0x4D, 0x5E), RGB(0xFF, 0x4D, 0x5E), RGB(0xFF, 0x4D, 0x5E))
/* text; the fill of tags and title bands */
#define C_FG        ui_col_pick(RGB(24, 20, 16), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF))
#define C_SOFT      ui_col_pick(RGB(24, 20, 16), RGB(0xE6, 0xEE, 0xFA), RGB(0xFA, 0xEC, 0xD6), RGB(0xEB, 0xEB, 0xEB))
/* second lines */
#define C_MUTED     (ui_high_contrast ? C_FG : ui_col_pick(RGB(72, 68, 56), RGB(0x9C, 0xAF, 0xCC), RGB(0xC7, 0xA6, 0x76), RGB(0xA3, 0xA3, 0xA3)))
/* quiet labels */
#define C_DIM       (ui_high_contrast ? C_MUTED : ui_col_pick(RGB(104, 96, 80), RGB(0x64, 0x77, 0x96), RGB(0x8A, 0x6C, 0x43), RGB(0x6E, 0x6E, 0x6E)))
/* text on C_FG and C_GOLD */
#define C_INK_DARK  ui_col_pick(RGB(240, 240, 232), RGB(0x00, 0x00, 0x00), RGB(0x00, 0x00, 0x00), RGB(0x00, 0x00, 0x00))
/* text on C_SURFHI */
#define C_ON        ui_col_pick(RGB(240, 240, 232), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF))
/* its second line */
#define C_ON_SOFT   ui_col_pick(RGB(208, 204, 192), RGB(0xE6, 0xEE, 0xFA), RGB(0xFA, 0xEC, 0xD6), RGB(0xEB, 0xEB, 0xEB))
/* quiet text on it */
#define C_ON_DIM    (ui_high_contrast ? C_ON_SOFT : ui_col_pick(RGB(152, 144, 128), RGB(0x7F, 0x93, 0xB5), RGB(0xA8, 0x87, 0x5A), RGB(0x8E, 0x8E, 0x8E)))
/* its mark */
#define C_ON_ACC    ui_col_pick(RGB(248, 160, 128), RGB(0xFF, 0xD4, 0x00), RGB(0xFF, 0xB8, 0x00), RGB(0xFF, 0xFF, 0xFF))
/* text on C_BLUE */
#define C_ON_BLUE   ui_col_pick(RGB(240, 240, 232), RGB(0xFF, 0xFF, 0xFF), RGB(0x00, 0x00, 0x00), RGB(0x00, 0x00, 0x00))

/* Exact uppercase / numeral cap height of each bitmap face in font_data.c.
 * Eliminates the 2-5px downward drift caused by using full font->ascent. */
static inline int ui_font_cap(const font_t *f)
{
    if (f == &font_g11)
        return 11;
    if (f == &font_g9)
        return 9;
    if (f == &font_g7)
        return 7;
    return 10; /* font_f18 */
}

/* Baseline y that optically centers a font's visible cap inside [y, y + h). */
static inline int ui_center_base(const font_t *f, int y, int h)
{
    return y + (h + ui_font_cap(f)) / 2;
}

static inline void ui_outline(int x, int y, int w, int h, uint32_t c)
{
    gfx_rect(x, y, w, 1, c);
    gfx_rect(x, y + h - 1, w, 1, c);
    gfx_rect(x, y, 1, h, c);
    gfx_rect(x + w - 1, y, 1, h, c);
}

/* Filled left-anchored ribbon whose right edge slants inward at ratio snum/sden. */
static inline void ui_ribbon_i(int x, int y, int w, int h, int snum, int sden, uint32_t c)
{
    if (h <= 0 || sden <= 0)
        return;
    for (int r = 0; r < h; r++) {
        int rw = w - (r * snum + sden / 2) / sden;
        if (rw > 0)
            gfx_rect(x, y + r, rw, 1, c);
    }
}

/* Single crisp diagonal stroke leaning right-to-left (top at x). */
static inline void ui_slash_i(int x, int y, int thick, int h, int snum, int sden, uint32_t c)
{
    if (h <= 0 || thick <= 0 || sden <= 0)
        return;
    for (int r = 0; r < h; r++) {
        int sx = x - (r * snum + sden / 2) / sden;
        gfx_rect(sx, y + r, thick, 1, c);
    }
}

/* Clean 1:4 slanted horizontal accent rule (reserved for splash & dialog titles). */
static inline void ui_slant_bar(int x, int y, int w, int h, uint32_t c)
{
    if (w > 0 && h > 0)
        gfx_rect(x, y, w, h, c);
}

/* A straight stroke w wide between two points. */
static inline void ui_stroke(float x0, float y0, float x1, float y1, float w, uint32_t c)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len2 = dx * dx + dy * dy;
    if (len2 < 0.0001f)
        return;
    /* one Newton step is plenty for a half width */
    float len = len2 > 1.0f ? (len2 + 1.0f) / 2.0f : 1.0f;
    for (int i = 0; i < 4; i++)
        len = (len + len2 / len) / 2.0f;
    float nx = -dy / len * w / 2, ny = dx / len * w / 2;
    gfx_quad(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}

/* Section header: a C_FG block for the title (its text is C_INK_DARK), the
 * accent bar after it, and a line along the bottom. */
static inline void ui_header_reload(int w, int h, int ribbon_w)
{
    gfx_rect(0, 0, w, h, C_BG);
    gfx_rect(0, 0, ribbon_w, h - 1, C_FG);
    gfx_rect(ribbon_w + 3, 0, 3, h - 1, C_ACCENT);
    gfx_rect(0, h - 1, w, 1, C_FG);
}

/* The chosen row: a C_SURFHI block with the accent bar at its left edge. Its
 * text is C_ON, C_ON_SOFT and C_ON_ACC. */
static inline void ui_focus_bar(int x, int y, int w, int h)
{
    if (w <= 16 || h <= 2)
        return;
    gfx_rect(x, y, w, h, C_SURFHI);
    gfx_rect(x, y, 4, h, C_ACCENT);
    gfx_mark(x, y, w, h, 0);
}

/* A tag: a short label in an ink block as wide as the label, and after it the
 * accent bar. Gives the x after it. */
static inline int ui_tag(const font_t *f, int x, int y, int h, const char *s, int bar)
{
    int w = gfx_text_width(f, s) + 11;
    gfx_rect(x, y, w, h, C_FG);
    if (bar)
        gfx_rect(x + w + 3, y, 3, h, C_ACCENT);
    gfx_text(f, x + 6, ui_center_base(f, y, h), s, C_INK_DARK, 0);
    return x + w + (bar ? 6 : 0);
}

/* A card on Home: an outline, or the chosen block over an accent shadow. */
static inline void ui_tile_card(int x, int y, int w, int h, int sel)
{
    if (w <= 12 || h <= 8)
        return;
    if (sel) {
        gfx_rect(x + 3, y + 3, w, h, C_ACCENT);       /* offset accent layer */
        gfx_rect(x, y, w, h, C_SURFHI);
        gfx_mark(x, y, w, h, 1);
    } else {
        gfx_rect(x, y, w, h, C_CARD);
        ui_outline(x, y, w, h, C_BORDER);
    }
}

/* Pure-integer 4-bar Wi-Fi signal strength meter (14x10 px, top-left at x, y). */
static inline void ui_signal_bars(int x, int y, int rssi, int sel)
{
    int level = rssi > -52 ? 4 : rssi > -64 ? 3 : rssi > -74 ? 2 : 1;
    uint32_t off_c = sel ? C_BLUE_DARK : C_TRACK;
    static const int heights[4] = { 3, 5, 7, 10 };
    for (int b = 0; b < 4; b++) {
        int bh = heights[b];
        uint32_t on_c = sel ? C_ON : C_FG;
        gfx_rect(x + b * 4, y + (10 - bh), 2, bh, b < level ? on_c : off_c);
    }
}

/* Pure-integer segmented level meter (e.g. 6-step Brightness bar). */
static inline void ui_level_meter(int x, int y, int val, int max_val, int sel)
{
    if (max_val <= 0)
        return;
    uint32_t off_c = sel ? C_ON_DIM : C_TRACK;
    for (int i = 0; i < max_val; i++) {
        uint32_t c;
        if (i < val)
            c = sel ? C_ON : C_FG;
        else
            c = off_c;
        gfx_rect(x + i * 6, y, 4, 7, c);
    }
}

#endif
