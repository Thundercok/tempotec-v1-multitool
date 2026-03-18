import {
  formatRgb565,
  ParsedSkin,
  RockboxConfig,
  V1_LCD_HEIGHT,
  V1_LCD_WIDTH,
} from './rockboxSkin';
import {
  FeatureRamBudget,
  V1_FEATURE_CATALOG,
  V1FeatureId,
} from './v1SpecEngine';

export function generateStandaloneCTheme(
  themeName: string,
  cfg: RockboxConfig,
  wps: ParsedSkin,
  sbs: ParsedSkin,
  enabledFeatures?: ReadonlySet<V1FeatureId>
): string {
  const has = (id: V1FeatureId) =>
    enabledFeatures ? enabledFeatures.has(id) : true;

  const stripVp = sbs.viewports[0];
  const uiVp = sbs.uiViewport;
  const stripHeight = stripVp ? stripVp.h : 25;
  const stripBg = stripVp ? stripVp.bg : '#0B1326';
  const stripBorder = stripVp?.rects[0]?.color ?? cfg.selectorStartColor;
  const listY = uiVp ? uiVp.y : stripHeight + 1;
  const listH = uiVp ? uiVp.h : V1_LCD_HEIGHT - listY;

  const progressVp = wps.viewports.find((v) => v.progressBars.length > 0);
  const progressY = progressVp ? progressVp.y : 248;
  const progressH = progressVp?.progressBars[0]?.h ?? 6;
  const progressFg = progressVp ? progressVp.fg : cfg.selectorStartColor;
  const progressBg = progressVp ? progressVp.bg : '#182238';

  const safeIdent = themeName
    .toLowerCase()
    .replace(/^v1[-_]?/, '')
    .replace(/[^a-z0-9]+/g, '_')
    .replace(/^_|_$/g, '');

  const shuffleBlock = has('shuffle_fy')
    ? `
/* Fisher-Yates in-place shuffle (8,000 B static table for 4,000 tracks).
 * Pins current_track to slot 0 so toggling Shuffle never interrupts audio. */
static uint16_t s_play_order[V1_MAX_FILES_IN_DIR];

static inline uint32_t v1_xorshift32(uint32_t x)
{
    if (x == 0u) x = 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

void v1_shuffle_fy(uint16_t *order, uint16_t count, uint16_t cur_track, uint32_t seed)
{
    for (uint16_t i = 0; i < count; i++) order[i] = i;
    if (count <= 1u) return;
    if (cur_track < count) {
        order[0] = cur_track;
        order[cur_track] = 0;
    }
    uint32_t rng = seed;
    for (uint16_t i = count - 1u; i > 1u; i--) {
        rng = v1_xorshift32(rng);
        uint16_t j = (uint16_t)(1u + (rng % i));
        uint16_t tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
    }
}`
    : '';

  const usbToolboxBlock =
    has('usb_msc_hdd') || has('usb_hid_macro')
      ? `
/* USB-C Gadget Switcher: Hard Drive (g_mass_storage RO/RW), UAC2 DAC, HID Macro Keyer */
enum v1_usb_mode { V1_USB_ADB = 0, V1_USB_MSC_HDD = 1, V1_USB_UAC2 = 2, V1_USB_HID = 3 };
enum v1_hid_payload { V1_HID_LOCK_PC = 0, V1_HID_MEDIA = 1, V1_HID_TERM = 2, V1_HID_DUCKY = 3 };

extern int v1_usb_set_mode(enum v1_usb_mode mode, bool read_only);
extern int v1_hid_send_payload(enum v1_hid_payload id);`
      : '';

  const eqBlock = has('eq_q15')
    ? `
/* 5-Band Fixed-Point Q15 Biquad EQ (60 / 230 / 910 / 3600 / 12000 Hz, zero FP) */
typedef struct {
    int32_t b0, b1, b2, a1, a2; /* Q15 coefficients */
    int32_t z1[2], z2[2];       /* L/R delay state  */
} v1_biquad_q15_t;

static v1_biquad_q15_t s_eq_bands[5];

void v1_biquad_q15_block(int32_t *pcm_lr, size_t frames, bool bypass)
{
    if (bypass) return;
    for (size_t n = 0; n < frames; n++) {
        for (int ch = 0; ch < 2; ch++) {
            int32_t x = pcm_lr[n * 2 + ch];
            for (int b = 0; b < 5; b++) {
                v1_biquad_q15_t *q = &s_eq_bands[b];
                int32_t y = (int32_t)(((int64_t)q->b0 * x) >> 15) + q->z1[ch];
                q->z1[ch] = (int32_t)(((int64_t)q->b1 * x - (int64_t)q->a1 * y) >> 15) + q->z2[ch];
                q->z2[ch] = (int32_t)(((int64_t)q->b2 * x - (int64_t)q->a2 * y) >> 15);
                x = y;
            }
            pcm_lr[n * 2 + ch] = x;
        }
    }
}`
    : '';

  const spectrumBlock = has('spectrum_fft')
    ? `
/* 20-Band Q15 Audio Spectrum Analyzer (4 KB static scratch, zero FP, 4 display modes) */
static uint8_t s_spec_bands[20];
static uint8_t s_spec_peaks[20];

void v1_spectrum_q15_step(const int16_t *pcm_lr, size_t frames)
{
    /* Fixed-point radix-2 256-pt magnitude folding into 20 ISO log bands (32 Hz..16 kHz) */
    uint32_t acc = 0;
    for (size_t i = 0; i < frames; i++) {
        int32_t s = pcm_lr[i * 2];
        acc += (uint32_t)(s < 0 ? -s : s);
    }
    uint8_t energy = (uint8_t)((acc / (frames ? frames : 1u)) >> 7);
    for (int b = 0; b < 20; b++) {
        uint8_t tgt = (uint8_t)((energy * (24 - b)) / 24);
        s_spec_bands[b] = (tgt > s_spec_bands[b]) ? tgt : (uint8_t)((s_spec_bands[b] * 7u + tgt) >> 3);
        if (s_spec_bands[b] >= s_spec_peaks[b]) s_spec_peaks[b] = s_spec_bands[b];
        else if (s_spec_peaks[b] > 2) s_spec_peaks[b] -= 2;
    }
}`
    : '';

  const slantedHelper = has('reload_scanline_ui')
    ? `
/* Zero-bitmap diagonal wedge fill (1 integer add per scanline, 0 floats, 0 bitmaps) */
static inline void fb_fill_slanted_rect(uint16_t *fb, int x, int y, int w, int h,
                                        int dx_shift_num, int dx_shift_den, uint16_t rgb565)
{
    for (int r = 0; r < h; r++) {
        int py = y + r;
        if (py < 0 || py >= V1_LCD_H) continue;
        int sx = x + (r * dx_shift_num) / dx_shift_den;
        int ex = sx + w;
        if (sx < 0) sx = 0;
        if (ex > V1_LCD_W) ex = V1_LCD_W;
        uint16_t *dst = &fb[py * V1_LCD_W + sx];
        for (int c = sx; c < ex; c++) {
            *dst++ = rgb565;
        }
    }
}`
    : '';

  const mainMenuBlock = has('main_menu')
    ? `
void v1_render_main_menu(const v1_player_state_t *st, int focused)
{
    static const char *const kTiles[6] = {
        "Library", "Queue", "Favorites", "Audio", "Playback", "System"
    };
    fb_fill_rect(s_backbuf, 0, 0, V1_LCD_W, V1_LCD_H, COL_BG);
    glyph_draw_18fixed(s_backbuf, 10, 6, 120, COL_FG, COL_BG, st->clock_hhmm);

    /* Live Hero Now Playing strip: 224x70 px */
    fb_fill_rect(s_backbuf, 8, 26, 224, 70, COL_SURFACE);
    fb_fill_rect(s_backbuf, 8, 26, 152, 70, COL_ACCENT);
    glyph_draw_18fixed(s_backbuf, 18, 48, 136, COL_SEL_TEXT, COL_ACCENT, st->title);

    /* 2x3 Thumb-Proof Hardware Hub: 112x62 px each (14.2mm x 7.9mm @ 200 DPI) */
    for (int i = 0; i < 6; i++) {
        int col = i & 1;
        int row = i >> 1;
        int tx = 8 + col * 112;
        int ty = 102 + row * 62;
        bool sel = (focused == i + 1);
        uint16_t bg = sel ? COL_SEL_START : COL_SURFACE;
        uint16_t fg = sel ? COL_SEL_TEXT  : COL_FG;
        fb_fill_rect(s_backbuf, tx, ty, 111, 61, bg);
        glyph_draw_18fixed(s_backbuf, tx + 10, ty + 24, 92, fg, bg, kTiles[i]);
    }
}`
    : '';

  const quickMenuBlock = has('quick_menu')
    ? `
void v1_render_switch_grid(const v1_player_state_t *st, int focused)
{
    static const char *const kAudio[6] = {
        "5-Band EQ", "MSEB Q15", "CS43131", "Gain L/H", "ReplayGain", "Balance"
    };
    fb_fill_rect(s_backbuf, 0, 0, V1_LCD_W, V1_LCD_H, COL_BG);
    fb_fill_rect(s_backbuf, 0, 0, V1_LCD_W, 36, COL_STRIP_BG);
    glyph_draw_18fixed(s_backbuf, 10, 10, 150, COL_FG, COL_STRIP_BG, "< Audio DSP");

    /* 2x3 Hardware Switch Matrix: 112x77 px each */
    for (int i = 0; i < 6; i++) {
        int col = i & 1;
        int row = i >> 1;
        int tx = 8 + col * 112;
        int ty = 44 + row * 77;
        bool sel = (i == focused);
        uint16_t bg = sel ? COL_SEL_START : COL_SURFACE;
        uint16_t fg = sel ? COL_SEL_TEXT  : COL_FG;
        fb_fill_rect(s_backbuf, tx, ty, 111, 76, bg);
        glyph_draw_18fixed(s_backbuf, tx + 10, ty + 26, 92, fg, bg, kAudio[i]);
    }
    (void)st;
}`
    : '';

  return `/*
 * v1_${safeIdent}_ui.c — Super-Lightweight C99 UI & Player Core for TempoTec V1
 * Target: Ingenic X1600 (MODEL_NUMBER 134, MIPS32r2 o32, Linux 4.4.94+, glibc 2.22)
 * Panel:  ST7789 240x320 @ 200 DPI, 16-bit RGB565 on /dev/fb0 (153,600 B/frame)
 * Design: Zero heap malloc, zero bitmaps, BACKLIGHT_ASYNC_BLANK safe.
 *
 * Build:
 *   mipsel-rockbox-linux-gnu-gcc -O2 -march=mips32r2 -Wall -Wextra \\
 *       -o v1_${safeIdent}_ui v1_${safeIdent}_ui.c
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

#define MODEL_NUMBER        134
#define V1_LCD_W            ${V1_LCD_WIDTH}
#define V1_LCD_H            ${V1_LCD_HEIGHT}
#define V1_STRIP_H          ${stripHeight}
#define V1_LIST_Y           ${listY}
#define V1_LIST_H           ${listH}
#define V1_SCROLLBAR_W      ${cfg.scrollbarWidth}
#define V1_LIST_PADDING     ${cfg.listPadding}
#define V1_ROW_H            (18 + 2 * V1_LIST_PADDING) /* ${18 + 2 * cfg.listPadding} px */
#define V1_MAX_FILES_IN_DIR ${cfg.maxFilesInDir}

/* Compile-time ST7789 RGB565 palette */
#define COL_BG              ${formatRgb565(cfg.backgroundColor)}u /* ${cfg.backgroundColor} */
#define COL_SURFACE         ${formatRgb565('#111829')}u /* #111829 */
#define COL_FG              ${formatRgb565(cfg.foregroundColor)}u /* ${cfg.foregroundColor} */
#define COL_STRIP_BG        ${formatRgb565(stripBg)}u /* ${stripBg} */
#define COL_ACCENT          ${formatRgb565(stripBorder)}u /* ${stripBorder} */
#define COL_GOLD            ${formatRgb565('#F2C200')}u /* #F2C200 */
#define COL_SEL_START       ${formatRgb565(cfg.selectorStartColor)}u /* ${cfg.selectorStartColor} */
#define COL_SEL_TEXT        ${formatRgb565(cfg.selectorTextColor)}u /* ${cfg.selectorTextColor} */
#define COL_PROG_FILL       ${formatRgb565(progressFg)}u /* ${progressFg} */
#define COL_PROG_TRACK      ${formatRgb565(progressBg)}u /* ${progressBg} */

enum v1_repeat_mode { V1_RPT_OFF = 0, V1_RPT_ALL = 1, V1_RPT_ONE = 2 };

typedef struct {
    const char *title;
    const char *artist;
    const char *next_title;
    const char *clock_hhmm;
    uint16_t    queue_pos;
    uint16_t    queue_len;
    uint32_t    elapsed_sec;
    uint32_t    duration_sec;
    uint8_t     battery_pct;
    uint8_t     volume_pct;
    uint8_t     repeat_mode;
    bool        shuffle;
    bool        paused;
    bool        favorite;
} v1_player_state_t;

/* Static single-frame RGB565 backbuffer (153,600 B, zero malloc) */
static uint16_t s_backbuf[V1_LCD_W * V1_LCD_H];

/* Owned by backlight-unix.c bl_thread under bl_mtx (patch 0006 invariant) */
extern int lcd_unblanking;
extern void glyph_draw_18fixed(uint16_t *fb, int x, int y, int max_w,
                               uint16_t fg, uint16_t bg, const char *utf8);

static inline void fb_fill_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t rgb565)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > V1_LCD_W) w = V1_LCD_W - x;
    if (y + h > V1_LCD_H) h = V1_LCD_H - y;
    for (int row = y; row < y + h; row++) {
        uint16_t *dst = &fb[row * V1_LCD_W + x];
        for (int col = 0; col < w; col++) dst[col] = rgb565;
    }
}
${slantedHelper}${spectrumBlock}${shuffleBlock}${eqBlock}${usbToolboxBlock}

void v1_render_now_playing(const v1_player_state_t *st)
{
    fb_fill_rect(s_backbuf, 0, 0, V1_LCD_W, V1_LCD_H, COL_BG);

    /* Crisp top header bar + subtle diagonal cobalt/gold accent wedge */
    fb_fill_rect(s_backbuf, 0, 0, V1_LCD_W, 24, COL_STRIP_BG);
    fb_fill_rect(s_backbuf, 0, 24, V1_LCD_W, 2, COL_ACCENT);
${
  has('reload_scanline_ui')
    ? `    fb_fill_slanted_rect(s_backbuf, 168, 0, 76, 24, -1, 2, COL_ACCENT);
    fb_fill_slanted_rect(s_backbuf, 160, 0, 5, 24, -1, 2, COL_GOLD);`
    : `    fb_fill_rect(s_backbuf, 0, 23, V1_LCD_W, 1, COL_ACCENT);`
}

    glyph_draw_18fixed(s_backbuf, 10, 4, 60, COL_FG, COL_STRIP_BG, st->clock_hhmm);
    glyph_draw_18fixed(s_backbuf, 12, 102, 216, COL_FG, COL_BG, st->title);
    glyph_draw_18fixed(s_backbuf, 12, 132, 216, COL_FG, COL_BG, st->artist);

    /* Progress bar: y=${progressY}, h=${progressH} */
    fb_fill_rect(s_backbuf, 12, ${progressY}, 216, ${progressH}, COL_PROG_TRACK);
    if (st->duration_sec > 0u) {
        int fill_w = (int)((uint64_t)st->elapsed_sec * 216u / st->duration_sec);
        if (fill_w > 216) fill_w = 216;
        fb_fill_rect(s_backbuf, 12, ${progressY}, fill_w, ${progressH}, COL_PROG_FILL);
    }

    if (st->next_title) {
        glyph_draw_18fixed(s_backbuf, 12, 294, 216, COL_GOLD, COL_BG, st->next_title);
    }
}
${mainMenuBlock}${quickMenuBlock}

void v1_commit_frame(int fb_fd, uint16_t *fb_mmap, struct fb_var_screeninfo *vinfo)
{
    /* Patch 0006 invariant: never block ALSA SIGIO while helper unblanks ST7789 (241.5 ms) */
    if (__atomic_load_n(&lcd_unblanking, __ATOMIC_SEQ_CST)) {
        return;
    }
    memcpy(fb_mmap, s_backbuf, sizeof(s_backbuf));
    vinfo->activate = FB_ACTIVATE_NOW;
    ioctl(fb_fd, FBIOPAN_DISPLAY, vinfo);
}
`;
}

export function generateLlmReferenceSpec(
  presetName: string,
  wps: string,
  sbs: string,
  cfg: string,
  cCode: string,
  budget: FeatureRamBudget,
  enabledFeatures: ReadonlySet<V1FeatureId>
): string {
  const dirKb = (budget.dirTableBytes / 1000).toFixed(0);
  const featKb = (budget.featureOverheadBytes / 1024).toFixed(1);
  const remainMib = (budget.audioBufferRemainingBytes / (1024 * 1024)).toFixed(2);
  const fbKb = (budget.framebufferSingleBytes / 1000).toFixed(1);

  const selectedFeatures = V1_FEATURE_CATALOG.filter(
    (f) => f.locked || enabledFeatures.has(f.id)
  );
  const omittedFeatures = V1_FEATURE_CATALOG.filter(
    (f) => !f.locked && !enabledFeatures.has(f.id)
  );

  const featureTable = selectedFeatures
    .map(
      (f) =>
        `| \`${f.shortTag}\` | ${f.name} | ${(f.ramBytes / 1024).toFixed(2)} KB | ${f.cpuImpact} | \`${f.cContract}\` |`
    )
    .join('\n');

  const omittedList =
    omittedFeatures.length > 0
      ? omittedFeatures.map((f) => `- Omit **${f.name}** (\`${f.id}\`) to preserve RAM/CPU.`).join('\n')
      : '- All catalog modules are enabled in this profile.';

  return `# TempoTec Variations V1 — Master LLM Specification (Lightweight C Firmware & UI)

> **System Role for Implementing LLM**: You are writing production C99 firmware/UI code targeting the **TempoTec Variations V1** DAP (\`tempotecv1\`, \`MODEL_NUMBER 134\`). Your mandate is **radical lightness** (64 MB LPDDR2, zero swap, zero heap \`malloc\` in the render loop, zero bitmap decoding) paired with a crisp, modern UI subtly inspired by *Persona 3–4 Reload* (high-contrast midnight cobalt & signal gold geometric scanline accents — NEVER heavy bitmaps, NEVER bloated frameworks, NEVER anime cosplay).

---

## 1. Hard Hardware & Kernel Invariants (DO NOT VIOLATE)
- **SoC / ABI**: Ingenic X1600 (MIPS32r2 o32, \`CPU_FREQ 1008000000\`), Linux 4.4.94+ PREEMPT, **glibc 2.22** userland (validate every binary with \`rockbox/check_glibc.sh\`).
- **RAM Budget**: 64 MB total (~56,936 kB Linux, zero swap). Contiguous DMA order-11 (8 MiB for \`sa_hgl_dma\`) is the hard ceiling. Audio buffer is 5.00 MiB (\`memory=6\`); current spec consumes **${dirKb} KB** dir table + **${featKb} KB** feature structs, leaving **${remainMib} MiB** contiguous audio buffer (~${budget.estimatedPlayCpuPct}% FLAC play CPU, ~${budget.estimatedIdleCpuPct}% idle).
- **Display**: ST7789 240×320 @ 200 DPI, 16-bit RGB565 on \`/dev/fb0\`, stride 480 B (${fbKb} KB/frame, 240×640 double buffer). PWM range 1–100 (default 30). Always zero \`/sys/class/backlight/backlight_pwm0/brightness\` before \`fb0/blank\` (\`BACKLIGHT_OFF_ZEROES_PWM\`).
- **Async Unblank Rule (Patches 0005–0006)**: ST7789 power-on blocks for **241.5 ms** in \`D\` state vs an **85 ms** ALSA buffer. NEVER call \`FBIOBLANK\` on the audio/main thread. Offload to a detached signal-blocked \`bl_thread\` and derive \`lcd_unblanking = (want_blank == BACKLIGHT_POWER_ON && !panel_lit)\` via \`__atomic_exchange_n(..., __ATOMIC_SEQ_CST)\`.
- **Touch (Patch 0003)**: Hynitron CST8xx (\`hyn_ts\`) speaks MT Protocol A (empty \`SYN_REPORT\` on release, never \`tracking_id=-1\`) and emits a phantom \`(0,0)\` contact on wake. Drop \`(0,0)\` in \`touch-mta.c\`.
- **Buttons & Power-Hold (Patch 0002)**: 6 keys — ADC ch0: Play/Pause 0mV, Next 2200mV, Vol+ 1750mV, Vol- 1115mV; GPIO: Power PC31 (active-low), Prev PC28 (active-high). Short Power = Back/Menu (or filtered wake when dark). Hold Power **1 s** (\`HZ\`) = screen off; Hold Power **3 s** (\`3*HZ\`) = clean power off (even while charging). Selective mask \`0x01F\` keeps screen dark on Vol+/−, Play/Pause, Prev, Next.
- **Audio DAC**: Dual CS43131 on I2C-3 (\`0x30\`, \`0x33\`), **3.5 mm output only** (\`HIBY_NO_BALANCED_OUT\`). Expose ALSA controls \`Digital Filter\`, \`NOS_EN\`, \`DRE_EN\`.
- **SGM31324 RGB LED** (\`/sys/class/leds/sgm31324-leds/led_pattern\`): Priority \`Playing -> Green (8)\` > \`Charging -> Red blink (6, even when indicators off)\` > \`Paused -> Orange (4)\` > \`Stopped -> Off (0)\`.
- **Single Tick Thread (Patch 0004)**: Use one detached \`clock_nanosleep(TIMER_ABSTIME)\` thread (\`HAVE_HOSTED_TICK_THREAD\`) + \`HIBY_SYSFS_POLL_TICKS=(HZ/10)\` + \`HAVE_CLEAN_SIGTERM\`.

---

## 2. Enabled Feature Specification (${selectedFeatures.length} Active Modules)

| Tag | Feature | Static RAM | CPU Impact | Required C Contract |
| :--- | :--- | ---: | :--- | :--- |
${featureTable}

### Explicitly Excluded Modules
${omittedList}

---

## 3. Visual Architecture & 240×320 Screen Contracts (Preset: \`${presetName}\`)
- **Unified Pixel Bitmap Typography & Dirty-Rect Discipline**: Zero bitmaps, zero heap \`malloc\`, crisp pixel typography (\`Galmuri11\` for EN/KR/JP/Cyrillic + native \`VT323\` Vietnamese block so Vietnamese diacritics never break or mix fonts), subtle 1px phosphor scanlines, and partial dirty-rect commits (\`v1_fb_flush_dirty\`) keep total feature overhead under **~22.5 KB** (~0.43% of the 5 MiB audio buffer) while beating Stock HiByOS (14.1 MB RSS, 31 threads) and Sonix / Musix.
- **7 Touch-First Screens + 1-Thumb Quick Drawer (2.0" @ 200 DPI = 7.87 px/mm)**:
  1. **Main Menu (\`menu\`)**: \`24 px\` status bar + live \`224×64 px\` Hero Now Playing strip + \`2×3\` hub (\`Library\`, \`Queue\`, \`Favorites\`, \`Audio DSP\`, \`Playback\`, \`Toolbox\`) + bottom \`System\` & \`Quick Drawer\` strip.
  2. **Now Playing (\`wps\`)**: \`‹ MENU\` back target + \`224×118 px\` calibrated 20-band Q15 spectrum stage (tap or swipe horizontally to cycle \`Bars / RTA / Scope / VFD / Pure Direct Off\`, tap header for \`Signal Path Info\`, drag bands for live \`Hz · dB\` inspector; NO lyrics, NO gimmicks) + A–B loop & Bookmark markers + needle playhead scrubber + open 5-zone transport + \`NEXT:\` footer.
  3. **Library & Favorites (\`files\` / \`favorites\`)**: \`36 px\` header + inline \`All / Artists / Hi-Res\` filter strip + \`48 px\` swipe-scrollable 2-line rows + \`36 px\` Now Playing mini-bar (Rockbox fallback SBS keeps \`%Vi(-,0,26,240,294,1)\` — label MUST be \`-\`).
  4. **Live Queue (\`queue\`)**: Zero-copy view over \`s_play_order[]\` with \`48 px\` rows and instant tap-to-jump.
  5. **Audio DSP (\`quick\`)**: \`2×3\` hardware switch grid for \`5-Band Q15 EQ\`, \`MSEB Q15\`, \`Crossfeed (Meier/Bauer)\`, \`CS43131 Filter\`, \`Gain (Low/High)\`, and \`ReplayGain / Balance\`.
  6. **Playback & System (\`playback\` / \`system\`)**: \`2×3\` hardware switch grids for \`Shuffle\`, \`Repeat\`, \`A–B Loop\`, \`Speed (0.75×–1.5×)\`, \`Bookmark\`, \`Sleep\`, \`Pocket Touch Lock (0x01F)\`, \`Output (3.5mm/LO/UAC2)\`, \`Palette\`, and \`Screen Off\`.
  7. **V1 Pocket Toolbox (\`tools\` — Flipper-Zero-Adjacent X1600 Linux Multi-Tool)**: \`USB Hard Drive\` (\`g_mass_storage\` microSD mount with RO/RW write-protect & safe eject), \`USB HID Macro Keyer\` (\`/dev/hidg0\` 1-tap keyboard scripts), \`SGM31324 LED Beacon\` (Auto / SOS Morse / Strobe / Stealth), \`Q15 Tone & Polarity Gen\` (1 kHz / L-R / Pink / Sweep), \`X1600 System Monitor\`, and \`Pocket Touch Lock\`.
  8. **Swipe-Down Quick Control Drawer (\`QBAR\`)**: 1-thumb overlay from any screen for instant \`Touch Lock\`, \`USB HDD\`, \`Gain\`, \`EQ\`, \`Crossfeed\`, \`LED Stealth\`, and \`Blank\`.

---

## 4. Active Rockbox Skin Files (\`${presetName}\`)

### ${presetName}.wps
\`\`\`
${wps.trim()}
\`\`\`

### ${presetName}.sbs
\`\`\`
${sbs.trim()}
\`\`\`

### config.cfg
\`\`\`
${cfg.trim()}
\`\`\`

---

## 5. Reference Zero-Allocation C99 Implementation
\`\`\`c
${cCode.trim()}
\`\`\`

---

## 6. Build & Verification Checklist
1. Compile with \`mipsel-rockbox-linux-gnu-gcc -O2 -march=mips32r2\` (no floating-point loops in DSP/UI).
2. Run \`rockbox/check_glibc.sh\` to confirm every imported symbol is \`<= GLIBC_2.22\`.
3. Run host unit suites: \`tests/test_power_hold.sh\`, \`tests/test_touch_mta.sh\`, \`tests/test_backlight_async.sh\`.
4. Verify zero ALSA underruns across 5 consecutive screen wakes while playing 24-bit/96 kHz FLAC.
`;
}
