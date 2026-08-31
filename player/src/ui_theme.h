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

/* Balanced 4-role dark audiophile palette (RGB565-safe):
 * True jet-black canvas, deep obsidian wells, P3R royal blue + single ice-cyan
 * slash, and surgical P4 yellow (#FFD400) + warm gold edge glow for active
 * hardware focus and live status highlights. */
#define C_BG        RGB(0x00, 0x00, 0x00) /* True jet-black overall canvas */
#define C_WELL      RGB(0x05, 0x09, 0x12) /* Deep midnight spectrum / footer well */
#define C_CARD      RGB(0x06, 0x0B, 0x15) /* Sharp obsidian instrument card well */
#define C_SURF      RGB(0x0B, 0x11, 0x1E) /* Sleek dark obsidian panel / sheet */
#define C_SURFHI    RGB(0x0F, 0x20, 0x44) /* Refined midnight-azure focus fill */
#define C_HAIR      RGB(0x1A, 0x26, 0x3D) /* Precision 1px structural hairline */
#define C_GRID      RGB(0x10, 0x1A, 0x2C) /* Subtle spectrum analyzer gridlines */
#define C_BORDER    RGB(0x23, 0x38, 0x62) /* Clean crisp stage / modal frame */
#define C_TRACK     RGB(0x1A, 0x27, 0x40) /* Unfilled scrubber / meter rail */
#define C_BLUE      RGB(0x16, 0x52, 0xFF) /* Signature P3R electric royal blue */
#define C_BLUE_DARK RGB(0x0C, 0x1C, 0x42) /* Calm unfocused hero / blue rail */
#define C_CYAN      RGB(0x38, 0xBD, 0xF8) /* Single crisp ice-cyan slash & treble */
#define C_GOLD      RGB(0xFF, 0xD4, 0x00) /* Surgical P4 yellow accent glow */
#define C_GOLD_GLOW RGB(0x94, 0x79, 0x00) /* Luminous warm gold 1px inner glow */
#define C_GOLD_WELL RGB(0x1E, 0x18, 0x03) /* Deep obsidian-gold active badge well */
#define C_FG        RGB(0xFF, 0xFF, 0xFF) /* Stark pure-white primary ink */
#define C_SOFT      RGB(0xE6, 0xEE, 0xFA) /* Composed ice-white inactive label */
#define C_MUTED     RGB(0x9C, 0xAF, 0xCC) /* Crisp silver-slate secondary text */
#define C_DIM       RGB(0x64, 0x77, 0x96) /* Legible blueprint graphite captions */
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
static inline void ui_header_reload(int w, int h, int ribbon_w)
{
    gfx_rect(0, 0, w, h, C_BG);
    ui_ribbon_i(0, 0, ribbon_w, h - 1, 3, 10, C_BLUE);
    ui_slash_i(ribbon_w + 3, 0, 2, h - 1, 3, 10, C_CYAN);
    gfx_rect(0, h - 1, w, 1, C_HAIR);
}

/* Refined physical-button focus bar:
 * rich midnight-azure elevated bar with a single clean 1:4 slanted trailing
 * cut, crisp royal-blue top/bottom razor edge, and a luminous Persona 4 yellow
 * (#FFD400) leading anchor with warm gold glow lips on pure black. */
static inline void ui_focus_bar(int x, int y, int w, int h)
{
    if (w <= 16 || h <= 2)
        return;
    for (int r = 0; r < h; r++) {
        int cut = (r + 2) / 4;
        int rw = w - cut;
        if (rw <= 0)
            continue;
        if (r == 0 || r == h - 1)
            gfx_rect(x, y + r, rw, 1, C_BLUE);
        else
            gfx_rect(x, y + r, rw, 1, C_SURFHI);
    }
    gfx_rect(x, y, 4, h, C_GOLD);
    gfx_rect(x + 4, y + 1, 1, h - 2, C_GOLD_GLOW);
    gfx_rect(x, y, 26, 2, C_GOLD);
    gfx_rect(x + 26, y, 12, 1, C_GOLD_GLOW);
    gfx_rect(x, y + h - 1, 18, 1, C_GOLD);
}

/* Sharp 90-degree obsidian hardware instrument card for the Main Menu deck:
 * Calm jet-obsidian frame when idle; elevated midnight-azure interior with
 * royal-blue perimeter and luminous Persona 4 yellow glow rails when active. */
static inline void ui_tile_card(int x, int y, int w, int h, int sel)
{
    if (w <= 12 || h <= 8)
        return;
    if (sel) {
        gfx_rect(x, y, w, h, C_SURFHI);
        ui_outline(x, y, w, h, C_BLUE);
        /* Luminous P4 yellow leading rail + warm gold edge halo + top/bottom anchors */
        gfx_rect(x, y, 4, h, C_GOLD);
        gfx_rect(x + 4, y + 1, 1, h - 2, C_GOLD_GLOW);
        gfx_rect(x, y, 32, 2, C_GOLD);
        gfx_rect(x + 32, y, 14, 1, C_GOLD_GLOW);
        gfx_rect(x, y + h - 2, 20, 2, C_GOLD);
        gfx_rect(x + w - 12, y + h - 1, 12, 1, C_GOLD_GLOW);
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
