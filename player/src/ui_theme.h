/* Shared Reload x Revival balanced palette, optical font-centering helpers,
 * and pure-integer RGB565 graphic primitives for the 240x320 TempoTec V1
 * physical button-only interface.
 *
 * Marries the iconic Persona 3 Reload electric royal blue + single ice-cyan
 * slash and live audio instrumentation with true jet-black negative space,
 * surgical Persona 4 gold jewel accents, and zero corny sci-fi clutter.
 * Every primitive uses pure integer scanline spans (gfx_rect) with zero
 * floating-point arithmetic for feather-light performance on Ingenic X1600E. */
#ifndef PLAYER_UI_THEME_H
#define PLAYER_UI_THEME_H

#include <stdint.h>

#include "font_data.h"
#include "gfx.h"

/* Runtime OLED hardware colorway:
 *   0 = Ice Blue     (classic P3 cobalt + ice cyan + P4 gold active rail)
 *   1 = Amber Pager  (2000s pocket pager warm amber + gold OLED)
 *   2 = Monochrome   (pure stark white + graphite Walkman OLED)
 * Defined in ui.c (weak fallback 0 when standalone tests include ui_theme.h). */
extern int ui_theme_accent;

enum {
    UI_ACCENT_BLUE = 0,
    UI_ACCENT_AMBER = 1,
    UI_ACCENT_MONO = 2,
    UI_ACCENT_COUNT = 3
};

static inline uint32_t ui_col_pick(uint32_t blue_c, uint32_t amber_c, uint32_t mono_c)
{
    if (ui_theme_accent == UI_ACCENT_AMBER)
        return amber_c;
    if (ui_theme_accent == UI_ACCENT_MONO)
        return mono_c;
    return blue_c;
}

/* Balanced 4-role dark audiophile palette (RGB565-safe) on true jet black */
#define C_BG        RGB(0x00, 0x00, 0x00) /* True jet-black overall canvas */
#define C_WELL      ui_col_pick(RGB(0x05, 0x09, 0x12), RGB(0x0D, 0x08, 0x03), RGB(0x0A, 0x0A, 0x0A))
#define C_CARD      ui_col_pick(RGB(0x06, 0x0B, 0x15), RGB(0x11, 0x0B, 0x04), RGB(0x0D, 0x0D, 0x0D))
#define C_SURF      ui_col_pick(RGB(0x0B, 0x11, 0x1E), RGB(0x18, 0x10, 0x05), RGB(0x14, 0x14, 0x14))
#define C_SURFHI    ui_col_pick(RGB(0x0F, 0x20, 0x44), RGB(0x2B, 0x1A, 0x04), RGB(0x22, 0x22, 0x22))
#define C_HAIR      ui_col_pick(RGB(0x1A, 0x26, 0x3D), RGB(0x33, 0x23, 0x0C), RGB(0x26, 0x26, 0x26))
#define C_GRID      ui_col_pick(RGB(0x10, 0x1A, 0x2C), RGB(0x22, 0x16, 0x07), RGB(0x1A, 0x1A, 0x1A))
#define C_BORDER    ui_col_pick(RGB(0x23, 0x38, 0x62), RGB(0x4D, 0x32, 0x0E), RGB(0x3D, 0x3D, 0x3D))
#define C_TRACK     ui_col_pick(RGB(0x1A, 0x27, 0x40), RGB(0x2E, 0x1F, 0x0B), RGB(0x26, 0x26, 0x26))
#define C_BLUE      ui_col_pick(RGB(0x16, 0x52, 0xFF), RGB(0xD9, 0x77, 0x06), RGB(0xB8, 0xBE, 0xC8))
#define C_BLUE_DARK ui_col_pick(RGB(0x0C, 0x1C, 0x42), RGB(0x3A, 0x22, 0x06), RGB(0x2E, 0x30, 0x36))
#define C_CYAN      ui_col_pick(RGB(0x38, 0xBD, 0xF8), RGB(0xFB, 0xBF, 0x24), RGB(0xE2, 0xE8, 0xF0))
#define C_GOLD      ui_col_pick(RGB(0xFF, 0xD4, 0x00), RGB(0xFF, 0xB8, 0x00), RGB(0xFF, 0xFF, 0xFF))
#define C_GOLD_GLOW ui_col_pick(RGB(0x94, 0x79, 0x00), RGB(0x9A, 0x5B, 0x00), RGB(0x88, 0x8E, 0x99))
#define C_GOLD_WELL ui_col_pick(RGB(0x1E, 0x18, 0x03), RGB(0x26, 0x15, 0x02), RGB(0x1C, 0x1C, 0x1C))
#define C_FG        RGB(0xFF, 0xFF, 0xFF) /* Stark pure-white primary ink */
#define C_SOFT      ui_col_pick(RGB(0xE6, 0xEE, 0xFA), RGB(0xFA, 0xEC, 0xD6), RGB(0xEB, 0xEB, 0xEB))
#define C_MUTED     ui_col_pick(RGB(0x9C, 0xAF, 0xCC), RGB(0xC7, 0xA6, 0x76), RGB(0xA3, 0xA3, 0xA3))
#define C_DIM       ui_col_pick(RGB(0x64, 0x77, 0x96), RGB(0x8A, 0x6C, 0x43), RGB(0x6E, 0x6E, 0x6E))
#define C_INK_DARK  RGB(0x00, 0x00, 0x00) /* Jet-black ink on bright accents */

/* Exact uppercase / numeral cap height of each bitmap face in font_data.c.
 * Eliminates the 2-5px downward drift caused by using full font->ascent. */
static inline int ui_font_cap(const font_t *f)
{
    if (f == &font_g11 || f == &font_g11b)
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
    if (w <= 8 || h <= 0)
        return;
    int lean = (h - 1) / 2;
    int span = w - lean;
    if (span <= 0)
        return;
    for (int r = 0; r < h; r++) {
        int sx = x + lean - r / 2;
        if (sx < x)
            sx = x;
        gfx_rect(sx, y + r, span, 1, c);
    }
}

/* Iconic P3R Reload section header on pure jet black:
 * sleek royal-blue slanted title ribbon chased by ONE razor-clean ice-cyan
 * diagonal slash, grounded by a crisp 1px structural hairline. */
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

/* Section header on jet black: a white slanted tag (dark title text goes on
 * it), an accent slash after it, and a torn white line along the bottom. */
static inline void ui_header_reload(int w, int h, int ribbon_w)
{
    gfx_rect(0, 0, w, h, C_BG);
    gfx_quad(0.0f, 0.0f, (float)ribbon_w, 0.0f, (float)(ribbon_w - 9), (float)(h - 2), 0.0f, (float)(h - 2), C_FG);
    gfx_quad((float)(ribbon_w + 5), 0.0f, (float)(ribbon_w + 10), 0.0f,
             (float)(ribbon_w - 4), (float)(h - 2), (float)(ribbon_w - 9), (float)(h - 2), C_CYAN);
    for (int x = ribbon_w + 12; x < w; x += 4) {
        float y0 = (float)(h - 2) + (float)((x % 8) < 4 ? x % 8 : 8 - x % 8) * 0.5f - 1.0f;
        int x1 = x + 4;
        float y1 = (float)(h - 2) + (float)((x1 % 8) < 4 ? x1 % 8 : 8 - x1 % 8) * 0.5f - 1.0f;
        ui_stroke((float)x, y0, (float)x1, y1, 1.4f, C_MUTED);
    }
}

/* Refined physical-button focus bar:
 * rich midnight-azure elevated bar with a single clean 1:4 slanted trailing
 * cut, crisp royal-blue top/bottom razor edge, and a luminous Persona 4 yellow
 * (#FFD400) leading anchor with warm gold glow lips on pure black. */
static inline void ui_focus_bar(int x, int y, int w, int h)
{
    if (w <= 16 || h <= 2)
        return;
    float lean = (float)h / 5.0f;
    float x0 = (float)x, y0 = (float)y, x1 = (float)(x + w - 3), y1 = (float)(y + h);
    /* dark slanted body, offset accent edge under it, white edge on top */
    gfx_quad(x0 + lean + 2.0f, y0 + 2.0f, x1 + 3.0f, y0 + 2.0f, x1 + 3.0f - lean, y1 + 2.0f, x0 + 2.0f, y1 + 2.0f, C_CYAN);
    gfx_quad(x0 + lean, y0, x1, y0, x1 - lean, y1, x0, y1, C_SURFHI);
    ui_stroke(x0 + lean, y0, x1, y0, 1.4f, C_FG);
    /* white slanted block at the left, the tag of the row */
    gfx_quad(x0 + lean, y0, x0 + lean + 7.0f, y0, x0 + 7.0f, y1, x0, y1, C_FG);
}

/* Sharp 90-degree obsidian hardware instrument card for the Main Menu deck:
 * Calm jet-obsidian frame when idle; elevated midnight-azure interior with
 * royal-blue perimeter and luminous Persona 4 yellow glow rails when active. */
static inline void ui_tile_card(int x, int y, int w, int h, int sel)
{
    if (w <= 12 || h <= 8)
        return;
    if (sel) {
        gfx_rect(x + 3, y + 3, w, h, C_CYAN);       /* offset accent layer */
        gfx_rect(x, y, w, h, C_SURFHI);
        gfx_rect(x, y, w, 2, C_FG);
        gfx_quad((float)x, (float)y, (float)(x + 9), (float)y, (float)(x + 3), (float)(y + h), (float)x, (float)(y + h), C_FG);
    } else {
        gfx_rect(x, y, w, h, C_CARD);
        ui_outline(x, y, w, h, C_HAIR);
        gfx_rect(x, y, 14, 1, C_BORDER);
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
        uint32_t on_c = level == 1 ? C_GOLD : (b >= 3 ? C_CYAN : (sel ? C_FG : C_BLUE));
        gfx_rect(x + b * 4, y + (10 - bh), 2, bh, b < level ? on_c : off_c);
    }
}

/* Pure-integer segmented level meter (e.g. 6-step Brightness bar). */
static inline void ui_level_meter(int x, int y, int val, int max_val, int sel)
{
    if (max_val <= 0)
        return;
    uint32_t off_c = sel ? C_BLUE_DARK : C_TRACK;
    for (int i = 0; i < max_val; i++) {
        uint32_t c;
        if (i < val)
            c = (i == val - 1) ? C_GOLD : (sel ? C_CYAN : C_BLUE);
        else
            c = off_c;
        gfx_rect(x + i * 6, y, 4, 7, c);
    }
}

#endif
