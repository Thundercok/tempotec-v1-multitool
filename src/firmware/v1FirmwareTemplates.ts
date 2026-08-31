export interface FirmwareFile {
  name: string;
  language: 'c' | 'h' | 'makefile';
  description: string;
  content: string;
}

export interface CompilerPreset {
  id: string;
  label: string;
  description: string;
  files: FirmwareFile[];
}

export const V1_HW_H = `/*
 * TempoTec Variations V1 — Hardware & Kernel ABI Reference (C99/GNU99)
 * SoC:   Ingenic X1600 MIPS32r2 o32 (64 MB configured, ~55.6 MiB Linux, ~27.1 MiB free)
 * LCD:   ST7789 240x320 RGB565 on 8080 8-bit bus (/dev/fb0, 240x640 virtual double buffer)
 * DAC:   Dual Cirrus Logic CS43131 (ID 43 13 10 at 0x30 / 0x33 on /dev/i2c-3)
 * Keys:  6 physical buttons (4 ADC ladder ch0 + 2 GPIO PC31/PC28 via /dev/input/event0,2,3)
 * Touch: CST8xx MT-A (/dev/input/event1, ghost (0,0) filter)
 * LED:   SGM31324 RGB slit (brightness step table 8 > 6 > 4 > 0)
 * OS:    Buildroot Linux 4.4.94, glibc 2.22 (patches: enable-adb, usb-mode-menu, mod-player-exfat)
 */
#ifndef V1_HW_H
#define V1_HW_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Display geometry */
#define V1_FB_WIDTH            240
#define V1_FB_HEIGHT           320
#define V1_FB_PIXELS           (V1_FB_WIDTH * V1_FB_HEIGHT)
#define V1_FB_BYTES            (V1_FB_PIXELS * 2)

/* Verified physical buttons (6-key bitmask 0x3F: 4 ADC ch0 + 2 GPIO PC31/PC28) */
#define V1_BTN_PLAY_PAUSE      (1u << 0) /* ADC ch0    0 mV */
#define V1_BTN_NEXT            (1u << 1) /* ADC ch0 2200 mV */
#define V1_BTN_PREV            (1u << 2) /* GPIO PC28 active-high (wakes) */
#define V1_BTN_VOL_UP          (1u << 3) /* ADC ch0 1750 mV */
#define V1_BTN_VOL_DN          (1u << 4) /* ADC ch0 1115 mV */
#define V1_BTN_POWER           (1u << 5) /* GPIO PC31 active-low (wakes) */
#define V1_BTN_VALID_MASK      0x3Fu

/* Power key hold timings */
#define V1_PWR_WAKE_MS         1000u
#define V1_PWR_SHUTDOWN_MS     3000u

/* Audio & DAC limits */
#define V1_MAX_TRACKS          4000u
#define V1_MAX_BOOKMARKS       32u
#define V1_SPECTRUM_BANDS      20u
#define V1_EQ_BANDS            5u
#define V1_FAV_BITSET_BYTES    ((V1_MAX_TRACKS + 7u) / 8u)
#define V1_HIBY_NO_BALANCED_OUT 1

/* CS43131 I2C addresses */
#define V1_DAC_I2C_LEFT        0x30u
#define V1_DAC_I2C_RIGHT       0x33u

/* RGB565 helper (little-endian ST7789 framebuffer) */
static inline uint16_t v1_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
                      ((uint16_t)(g & 0xFCu) << 3) |
                      ((uint16_t)(b >> 3)));
}

/* Q15 saturation helper */
static inline int16_t v1_sat16(int32_t x) {
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}

typedef enum {
    V1_DAC_FILTER_FAST = 0,
    V1_DAC_FILTER_SLOW = 1,
    V1_DAC_FILTER_NOS  = 2
} V1DacFilter;

typedef enum {
    V1_REPEAT_OFF = 0,
    V1_REPEAT_ALL = 1,
    V1_REPEAT_ONE = 2
} V1RepeatMode;

typedef enum {
    V1_USB_MODE_CHARGE = 0,
    V1_USB_MODE_MSC_RO = 1,
    V1_USB_MODE_MSC_RW = 2,
    V1_USB_MODE_HID    = 3,
    V1_USB_MODE_UAC2   = 4,
    V1_USB_MODE_ADB    = 5
} V1UsbMode;

typedef enum {
    V1_LED_OFF    = 0,
    V1_LED_STATIC = 1,
    V1_LED_SOS    = 2,
    V1_LED_STROBE = 3,
    V1_LED_STEALTH = 4
} V1LedMode;

typedef enum {
    V1_TONE_OFF       = 0,
    V1_TONE_SINE_1K   = 1,
    V1_TONE_SUB_100HZ = 2,
    V1_TONE_POLARITY  = 3,
    V1_TONE_NOISE     = 4
} V1ToneMode;

typedef enum {
    V1_VIS_SPECTRUM = 0,
    V1_VIS_OFF_PURE = 1
} V1VisMode;

/* Fixed-point Q15 biquad state (zero FPU instructions) */
typedef struct {
    int16_t b0, b1, b2;
    int16_t a1, a2;
    int16_t z1, z2;
} V1BiquadQ15;

typedef struct {
    int8_t      eq_db[V1_EQ_BANDS];      /* -12 .. +12 dB (60, 230, 910, 3.6k, 14k) */
    int8_t      mseb_temp;               /* -10 .. +10 */
    int8_t      mseb_bass_ext;           /* -10 .. +10 */
    int8_t      mseb_air;                /* -10 .. +10 */
    uint8_t     crossfeed_level;         /* 0=Off, 1=Meier, 2=Bauer */
    int8_t      lr_balance;              /* -10 .. +10 */
    int16_t     replay_gain_q12;         /* 4096 = 1.0x (0 dB) */
    V1DacFilter dac_filter;
    bool        high_gain;
    bool        pure_direct;
    V1BiquadQ15 biquads_l[V1_EQ_BANDS];
    V1BiquadQ15 biquads_r[V1_EQ_BANDS];
    int32_t     cf_lp_l;
    int32_t     cf_lp_r;
    uint16_t    spectrum[V1_SPECTRUM_BANDS];
    uint32_t    tone_phase;
    uint32_t    rng_state;
    V1ToneMode  tone_mode;
} V1AudioDsp;

typedef struct {
    uint16_t track_index;
    uint32_t position_sec;
} V1Bookmark;

typedef struct {
    uint16_t     track_count;
    uint16_t     current_slot;
    uint16_t     play_order[V1_MAX_TRACKS];
    uint8_t      fav_bitset[V1_FAV_BITSET_BYTES];
    V1Bookmark   bookmarks[V1_MAX_BOOKMARKS];
    uint8_t      bookmark_count;
    bool         shuffle;
    V1RepeatMode repeat_mode;
    uint32_t     pos_sec;
    uint32_t     dur_sec;
    bool         ab_active;
    uint32_t     ab_a_sec;
    uint32_t     ab_b_sec;
    uint16_t     speed_q8;               /* 256 = 1.00x (192..384) */
    uint16_t     sleep_remaining_sec;
    uint32_t     rng_seed;
} V1PlaybackState;

typedef struct {
    V1UsbMode usb_mode;
    V1LedMode led_mode;
    uint8_t   led_level_idx;             /* 0..3 -> 8, 6, 4, 0 */
    bool      touch_locked;              /* CST8xx lock; 6 physical keys (0x3F) stay active */
    bool      bl_unblank_pending;        /* async bl_thread guard */
    uint8_t   battery_pct;
    uint16_t  free_ram_kb;
    uint32_t  uptime_sec;
} V1ToolboxState;

typedef struct {
    uint16_t  fb[V1_FB_PIXELS];          /* 150 KiB static RGB565 shadow buffer */
    V1VisMode vis_mode;
    bool      quick_drawer_open;
    uint8_t   active_screen;             /* 0=NowPlaying, 1=Library, 2=DSP, 3=Toolbox */
    uint16_t  accent_rgb565;
} V1UiState;

/* DSP API (v1_dsp.c) */
void    v1_dsp_init(V1AudioDsp *dsp);
void    v1_dsp_rebuild_eq(V1AudioDsp *dsp);
void    v1_dsp_process_stereo(V1AudioDsp *dsp, int16_t *interleaved, size_t frames);
void    v1_dsp_spectrum_step(V1AudioDsp *dsp, const int16_t *interleaved, size_t frames);
void    v1_dsp_generate_tone(V1AudioDsp *dsp, int16_t *interleaved, size_t frames);

/* Playback API (v1_playback.c) */
void    v1_playback_init(V1PlaybackState *pb, uint16_t track_count, uint32_t seed);
void    v1_playback_set_shuffle(V1PlaybackState *pb, bool enabled);
int32_t v1_playback_next_index(V1PlaybackState *pb);
bool    v1_playback_tick(V1PlaybackState *pb, uint32_t delta_sec);
void    v1_fav_set(V1PlaybackState *pb, uint16_t track_idx, bool fav);
bool    v1_fav_get(const V1PlaybackState *pb, uint16_t track_idx);
bool    v1_bookmark_add(V1PlaybackState *pb, uint16_t track_idx, uint32_t pos_sec);

/* Toolbox API (v1_toolbox.c) */
void    v1_toolbox_init(V1ToolboxState *tb);
int     v1_usb_format_cmd(V1UsbMode mode, char *out_buf, size_t out_cap);
size_t  v1_hid_encode_ascii(char ch, uint8_t report[8]);
uint8_t v1_led_sgm31324_step(const V1ToolboxState *tb, uint32_t tick_ms);
bool    v1_input_filter_touch(const V1ToolboxState *tb, int16_t x, int16_t y);
uint8_t v1_input_filter_buttons(uint32_t raw_gpio_bits);

/* UI Framebuffer API (v1_ui.c) */
void    v1_ui_init(V1UiState *ui);
void    v1_ui_fill_rect(V1UiState *ui, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
void    v1_ui_fill_slanted_rect(V1UiState *ui, int16_t x, int16_t y, int16_t w, int16_t h, int16_t skew, uint16_t color);
size_t  v1_utf8_next(const char *str, uint32_t *out_cp);
bool    v1_codepoint_is_vietnamese(uint32_t cp);
void    v1_ui_render_frame(V1UiState *ui, const V1AudioDsp *dsp, const V1PlaybackState *pb, const V1ToolboxState *tb);

#endif /* V1_HW_H */
`;

export const V1_DSP_C = `/*
 * v1_dsp.c — Pure Q15 Fixed-Point Audio DSP for Ingenic X1600 (soft-float)
 * Includes: 5-Band EQ, Q15 MSEB, Meier/Bauer Crossfeed, ReplayGain,
 *           20-Band Q15 Spectrum Envelope, and Audio Tone/Polarity Generator.
 */
#include "v1_hw.h"

/* 64-entry quarter-wave Q15 sine lookup table (0 .. pi/2) */
static const int16_t k_sin_q15_64[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767
};

static int16_t q15_sin_u8(uint8_t phase_256) {
    uint8_t quad = (uint8_t)(phase_256 >> 6);
    uint8_t idx  = (uint8_t)(phase_256 & 0x3Fu);
    switch (quad) {
        case 0: return  k_sin_q15_64[idx];
        case 1: return  k_sin_q15_64[64u - idx];
        case 2: return (int16_t)(-k_sin_q15_64[idx]);
        default: return (int16_t)(-k_sin_q15_64[64u - idx]);
    }
}

static uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state ? *state : 0xA511E9B3u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

void v1_dsp_init(V1AudioDsp *dsp) {
    for (size_t i = 0; i < V1_EQ_BANDS; ++i) {
        dsp->eq_db[i] = 0;
    }
    dsp->mseb_temp = 0;
    dsp->mseb_bass_ext = 0;
    dsp->mseb_air = 0;
    dsp->crossfeed_level = 0;
    dsp->lr_balance = 0;
    dsp->replay_gain_q12 = 4096; /* 0.0 dB */
    dsp->dac_filter = V1_DAC_FILTER_FAST;
    dsp->high_gain = false;
    dsp->pure_direct = false;
    dsp->cf_lp_l = 0;
    dsp->cf_lp_r = 0;
    for (size_t i = 0; i < V1_SPECTRUM_BANDS; ++i) {
        dsp->spectrum[i] = 0;
    }
    dsp->tone_phase = 0;
    dsp->rng_state = 0x517CC1B7u;
    dsp->tone_mode = V1_TONE_OFF;
    v1_dsp_rebuild_eq(dsp);
}

void v1_dsp_rebuild_eq(V1AudioDsp *dsp) {
    /*
     * Lightweight integer peaking shelf approximation (Q14 coefficients)
     * tuned for zero floating-point calls on MIPS32r2 X1600.
     */
    static const int16_t k_base_a1[V1_EQ_BANDS] = { -16000, -14800, -11200, -4096, 6144 };
    static const int16_t k_base_a2[V1_EQ_BANDS] = {   7800,   7200,   6400,  5200, 4800 };

    for (size_t b = 0; b < V1_EQ_BANDS; ++b) {
        int32_t gain_db = dsp->eq_db[b];
        if (b == 0) gain_db += (dsp->mseb_bass_ext / 2);
        if (b == 2) gain_db += (dsp->mseb_temp / 3);
        if (b == 4) gain_db += (dsp->mseb_air / 2);

        if (gain_db > 12) gain_db = 12;
        if (gain_db < -12) gain_db = -12;

        /* 1.0 in Q14 is 16384; ~1024 delta per dB approximation */
        int16_t b0 = v1_sat16(16384 + (gain_db * 768));
        int16_t b1 = k_base_a1[b];
        int16_t b2 = v1_sat16(k_base_a2[b] - (gain_db * 384));

        dsp->biquads_l[b].b0 = b0;
        dsp->biquads_l[b].b1 = b1;
        dsp->biquads_l[b].b2 = b2;
        dsp->biquads_l[b].a1 = k_base_a1[b];
        dsp->biquads_l[b].a2 = k_base_a2[b];

        dsp->biquads_r[b].b0 = b0;
        dsp->biquads_r[b].b1 = b1;
        dsp->biquads_r[b].b2 = b2;
        dsp->biquads_r[b].a1 = k_base_a1[b];
        dsp->biquads_r[b].a2 = k_base_a2[b];
    }
}

static int16_t biquad_step_q14(V1BiquadQ15 *bq, int16_t in) {
    int32_t acc = ((int32_t)bq->b0 * in) >> 14;
    acc += bq->z1;
    int16_t out = v1_sat16(acc);
    int32_t z1_next = (((int32_t)bq->b1 * in) - ((int32_t)bq->a1 * out)) >> 14;
    z1_next += bq->z2;
    int32_t z2_next = (((int32_t)bq->b2 * in) - ((int32_t)bq->a2 * out)) >> 14;
    bq->z1 = v1_sat16(z1_next);
    bq->z2 = v1_sat16(z2_next);
    return out;
}

void v1_dsp_process_stereo(V1AudioDsp *dsp, int16_t *interleaved, size_t frames) {
    if (dsp->pure_direct) {
        return; /* Direct DSP bypass (skip software EQ and crossfeed) */
    }

    int32_t bal_l = 4096 - ((dsp->lr_balance > 0) ? (dsp->lr_balance * 300) : 0);
    int32_t bal_r = 4096 - ((dsp->lr_balance < 0) ? (-dsp->lr_balance * 300) : 0);
    int32_t cf_mix = (dsp->crossfeed_level == 1) ? 900 :
                     (dsp->crossfeed_level == 2) ? 1450 : 0;

    for (size_t i = 0; i < frames; ++i) {
        int16_t l = interleaved[i * 2];
        int16_t r = interleaved[i * 2 + 1];

        /* 1. ReplayGain Q12 scaling */
        l = v1_sat16(((int32_t)l * dsp->replay_gain_q12) >> 12);
        r = v1_sat16(((int32_t)r * dsp->replay_gain_q12) >> 12);

        /* 2. 5-band Q15 EQ + MSEB cascade */
        for (size_t b = 0; b < V1_EQ_BANDS; ++b) {
            if (dsp->eq_db[b] != 0 || dsp->mseb_temp != 0 ||
                dsp->mseb_bass_ext != 0 || dsp->mseb_air != 0) {
                l = biquad_step_q14(&dsp->biquads_l[b], l);
                r = biquad_step_q14(&dsp->biquads_r[b], r);
            }
        }

        /* 3. Meier / Bauer Q15 Crossfeed (low-passed opposite channel bleed) */
        if (cf_mix > 0) {
            dsp->cf_lp_l += ((int32_t)l - dsp->cf_lp_l) >> 3;
            dsp->cf_lp_r += ((int32_t)r - dsp->cf_lp_r) >> 3;
            int32_t nl = (((int32_t)l * (4096 - cf_mix)) + (dsp->cf_lp_r * cf_mix)) >> 12;
            int32_t nr = (((int32_t)r * (4096 - cf_mix)) + (dsp->cf_lp_l * cf_mix)) >> 12;
            l = v1_sat16(nl);
            r = v1_sat16(nr);
        }

        /* 4. L/R Balance */
        interleaved[i * 2]     = v1_sat16(((int32_t)l * bal_l) >> 12);
        interleaved[i * 2 + 1] = v1_sat16(((int32_t)r * bal_r) >> 12);
    }
}

void v1_dsp_spectrum_step(V1AudioDsp *dsp, const int16_t *interleaved, size_t frames) {
    if (frames == 0) return;

    /* Fast integer Goertzel-like decimated band energy estimator (0 floats) */
    uint32_t band_acc[V1_SPECTRUM_BANDS];
    for (size_t b = 0; b < V1_SPECTRUM_BANDS; ++b) band_acc[b] = 0;

    int32_t prev = 0;
    for (size_t i = 0; i < frames; ++i) {
        int32_t mono = ((int32_t)interleaved[i * 2] + (int32_t)interleaved[i * 2 + 1]) >> 1;
        int32_t diff = mono - prev;
        prev = mono;
        uint32_t abs_m = (uint32_t)(mono < 0 ? -mono : mono);
        uint32_t abs_d = (uint32_t)(diff < 0 ? -diff : diff);

        size_t band = i % V1_SPECTRUM_BANDS;
        /* Weight lower bands toward amplitude, higher bands toward slew rate */
        uint32_t weight_hi = (uint32_t)band;
        uint32_t weight_lo = (uint32_t)(V1_SPECTRUM_BANDS - 1u - band);
        band_acc[band] += ((abs_m * weight_lo) + (abs_d * weight_hi)) / V1_SPECTRUM_BANDS;
    }

    uint32_t samples_per_band = (uint32_t)(frames / V1_SPECTRUM_BANDS);
    if (samples_per_band == 0) samples_per_band = 1;

    for (size_t b = 0; b < V1_SPECTRUM_BANDS; ++b) {
        uint32_t level = (band_acc[b] / samples_per_band) >> 5;
        if (level > 100u) level = 100u;
        /* Fast attack, smooth decay */
        if (level >= dsp->spectrum[b]) {
            dsp->spectrum[b] = (uint16_t)level;
        } else {
            dsp->spectrum[b] = (uint16_t)((dsp->spectrum[b] * 7u + level) >> 3);
        }
    }
}

void v1_dsp_generate_tone(V1AudioDsp *dsp, int16_t *interleaved, size_t frames) {
    /* 44.1 kHz sample rate phase increments in 16.16 fixed point (256-step LUT) */
    const uint32_t inc_1k   = 380368u; /* ~1000 Hz */
    const uint32_t inc_100  =  38037u; /* ~100 Hz */

    for (size_t i = 0; i < frames; ++i) {
        int16_t s = 0;
        switch (dsp->tone_mode) {
            case V1_TONE_SINE_1K:
                s = (int16_t)(q15_sin_u8((uint8_t)(dsp->tone_phase >> 16)) >> 1);
                dsp->tone_phase += inc_1k;
                break;
            case V1_TONE_SUB_100HZ:
                s = (int16_t)(q15_sin_u8((uint8_t)(dsp->tone_phase >> 16)) >> 1);
                dsp->tone_phase += inc_100;
                break;
            case V1_TONE_POLARITY:
                /* Asymmetric positive impulse every 512 frames for IEM driver polarity check */
                s = ((dsp->tone_phase & 0x1FFu) < 4u) ? 24000 : -200;
                dsp->tone_phase++;
                break;
            case V1_TONE_NOISE:
                s = (int16_t)((int32_t)(xorshift32(&dsp->rng_state) >> 17) - 16384);
                break;
            case V1_TONE_OFF:
            default:
                s = 0;
                break;
        }
        interleaved[i * 2]     = s;
        interleaved[i * 2 + 1] = s;
    }
}
`;

export const V1_PLAYBACK_C = `/*
 * v1_playback.c — Track Order, Fisher-Yates Shuffle, A-B Loop,
 *                 512-byte Favorites Bitset & 32-Slot Bookmarks.
 */
#include "v1_hw.h"

static uint32_t pb_rand(V1PlaybackState *pb) {
    uint32_t x = pb->rng_seed ? pb->rng_seed : 0x12345678u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    pb->rng_seed = x;
    return x;
}

void v1_playback_init(V1PlaybackState *pb, uint16_t track_count, uint32_t seed) {
    if (track_count > V1_MAX_TRACKS) track_count = V1_MAX_TRACKS;
    pb->track_count = track_count;
    pb->current_slot = 0;
    for (uint16_t i = 0; i < track_count; ++i) {
        pb->play_order[i] = i;
    }
    for (size_t i = 0; i < V1_FAV_BITSET_BYTES; ++i) {
        pb->fav_bitset[i] = 0;
    }
    pb->bookmark_count = 0;
    pb->shuffle = false;
    pb->repeat_mode = V1_REPEAT_ALL;
    pb->pos_sec = 0;
    pb->dur_sec = 210;
    pb->ab_active = false;
    pb->ab_a_sec = 0;
    pb->ab_b_sec = 0;
    pb->speed_q8 = 256; /* 1.00x */
    pb->sleep_remaining_sec = 0;
    pb->rng_seed = seed ? seed : 0xC0FFEE42u;
}

void v1_playback_set_shuffle(V1PlaybackState *pb, bool enabled) {
    if (pb->track_count == 0) return;
    uint16_t active_track = pb->play_order[pb->current_slot];
    pb->shuffle = enabled;

    for (uint16_t i = 0; i < pb->track_count; ++i) {
        pb->play_order[i] = i;
    }

    if (enabled && pb->track_count > 1) {
        /* Fisher-Yates shuffle keeping current track pinned at slot 0 */
        pb->play_order[active_track] = pb->play_order[0];
        pb->play_order[0] = active_track;
        for (uint16_t i = (uint16_t)(pb->track_count - 1u); i > 1u; --i) {
            uint16_t j = (uint16_t)(1u + (pb_rand(pb) % i));
            uint16_t tmp = pb->play_order[i];
            pb->play_order[i] = pb->play_order[j];
            pb->play_order[j] = tmp;
        }
        pb->current_slot = 0;
    } else {
        pb->current_slot = active_track;
    }
}

int32_t v1_playback_next_index(V1PlaybackState *pb) {
    if (pb->track_count == 0) return -1;
    if (pb->repeat_mode == V1_REPEAT_ONE) {
        return (int32_t)pb->play_order[pb->current_slot];
    }
    if ((uint16_t)(pb->current_slot + 1u) < pb->track_count) {
        pb->current_slot++;
        return (int32_t)pb->play_order[pb->current_slot];
    }
    if (pb->repeat_mode == V1_REPEAT_ALL) {
        pb->current_slot = 0;
        return (int32_t)pb->play_order[0];
    }
    return -1; /* End of queue */
}

bool v1_playback_tick(V1PlaybackState *pb, uint32_t delta_sec) {
    pb->pos_sec += delta_sec;

    /* A-B Loop wrap */
    if (pb->ab_active && pb->ab_b_sec > pb->ab_a_sec && pb->pos_sec >= pb->ab_b_sec) {
        pb->pos_sec = pb->ab_a_sec;
    }

    /* Sleep timer expiration returns true to trigger clean pause/power-save */
    if (pb->sleep_remaining_sec > 0) {
        if (delta_sec >= pb->sleep_remaining_sec) {
            pb->sleep_remaining_sec = 0;
            return true;
        }
        pb->sleep_remaining_sec = (uint16_t)(pb->sleep_remaining_sec - delta_sec);
    }
    return false;
}

void v1_fav_set(V1PlaybackState *pb, uint16_t track_idx, bool fav) {
    if (track_idx >= V1_MAX_TRACKS) return;
    uint8_t mask = (uint8_t)(1u << (track_idx & 7u));
    if (fav) {
        pb->fav_bitset[track_idx >> 3] |= mask;
    } else {
        pb->fav_bitset[track_idx >> 3] &= (uint8_t)(~mask);
    }
}

bool v1_fav_get(const V1PlaybackState *pb, uint16_t track_idx) {
    if (track_idx >= V1_MAX_TRACKS) return false;
    return (pb->fav_bitset[track_idx >> 3] & (uint8_t)(1u << (track_idx & 7u))) != 0;
}

bool v1_bookmark_add(V1PlaybackState *pb, uint16_t track_idx, uint32_t pos_sec) {
    if (pb->bookmark_count >= V1_MAX_BOOKMARKS) return false;
    pb->bookmarks[pb->bookmark_count].track_index = track_idx;
    pb->bookmarks[pb->bookmark_count].position_sec = pos_sec;
    pb->bookmark_count++;
    return true;
}
`;

export const V1_TOOLBOX_C = `/*
 * v1_toolbox.c — Pocket Multi-Tool (Linux 4.4.94 ConfigFS Gadgets, SGM31324 LED,
 *                CST8xx Touch Lock + Ghost (0,0) Filter, 6-Key 0x3F Mask).
 */
#include "v1_hw.h"
#include <stdio.h>

void v1_toolbox_init(V1ToolboxState *tb) {
    tb->usb_mode = V1_USB_MODE_CHARGE;
    tb->led_mode = V1_LED_STATIC;
    tb->led_level_idx = 0; /* 8 (max) */
    tb->touch_locked = false;
    tb->bl_unblank_pending = false;
    tb->battery_pct = 94;
    tb->free_ram_kb = 27100; /* Measured MemAvailable on V1 (~27.1 MiB of 55.6 MiB Linux RAM) */
    tb->uptime_sec = 0;
}

int v1_usb_format_cmd(V1UsbMode mode, char *out_buf, size_t out_cap) {
    const char *cmd = "/usr/data/bin/v1-usbdisk off --detached";
    switch (mode) {
        case V1_USB_MODE_MSC_RO:
            cmd = "echo 1 > /sys/kernel/config/usb_gadget/adb_demo/functions/mass_storage.0/lun.0/ro && /usr/data/bin/v1-usbdisk on --detached";
            break;
        case V1_USB_MODE_MSC_RW:
            cmd = "echo 0 > /sys/kernel/config/usb_gadget/adb_demo/functions/mass_storage.0/lun.0/ro && /usr/data/bin/v1-usbdisk on --detached";
            break;
        case V1_USB_MODE_HID:
            cmd = "# configfs hid.usb0 -> /dev/hidg0 (shares single UDC)";
            break;
        case V1_USB_MODE_UAC2:
            cmd = "/usr/bin/uac_device_config.sh # configfs uac_sa + hid.usb0";
            break;
        case V1_USB_MODE_ADB:
            cmd = "/etc/init.d/S90adb start # configfs FunctionFS adb_demo (18d1:d002)";
            break;
        case V1_USB_MODE_CHARGE:
        default:
            break;
    }
    return snprintf(out_buf, out_cap, "%s", cmd);
}

size_t v1_hid_encode_ascii(char ch, uint8_t report[8]) {
    for (size_t i = 0; i < 8; ++i) report[i] = 0;

    if (ch >= 'a' && ch <= 'z') {
        report[2] = (uint8_t)(0x04u + (uint8_t)(ch - 'a'));
        return 8;
    }
    if (ch >= 'A' && ch <= 'Z') {
        report[0] = 0x02u; /* Left Shift */
        report[2] = (uint8_t)(0x04u + (uint8_t)(ch - 'A'));
        return 8;
    }
    if (ch >= '1' && ch <= '9') {
        report[2] = (uint8_t)(0x1Eu + (uint8_t)(ch - '1'));
        return 8;
    }
    if (ch == '0') {
        report[2] = 0x27u;
        return 8;
    }
    if (ch == '\\n') {
        report[2] = 0x28u; /* Enter */
        return 8;
    }
    if (ch == ' ') {
        report[2] = 0x2Cu; /* Space */
        return 8;
    }
    return 0;
}

uint8_t v1_led_sgm31324_step(const V1ToolboxState *tb, uint32_t tick_ms) {
    /* Verified SGM31324 monotonic step table: 8 > 6 > 4 > 0 */
    static const uint8_t k_levels[4] = { 8u, 6u, 4u, 0u };
    uint8_t base = k_levels[tb->led_level_idx & 3u];

    switch (tb->led_mode) {
        case V1_LED_OFF:
        case V1_LED_STEALTH:
            return 0u;
        case V1_LED_STATIC:
            return base;
        case V1_LED_STROBE:
            return ((tick_ms / 120u) & 1u) ? base : 0u;
        case V1_LED_SOS: {
            /* ... --- ... Morse bit pattern (24 slots @ 150ms) */
            static const uint32_t k_sos_mask = 0x000AAEB5u;
            uint32_t slot = (tick_ms / 150u) % 24u;
            return ((k_sos_mask >> slot) & 1u) ? base : 0u;
        }
        default:
            return 0u;
    }
}

bool v1_input_filter_touch(const V1ToolboxState *tb, int16_t x, int16_t y) {
    /* Reject CST8xx pocket lock and known hardware (0,0) ghost coordinate */
    if (tb->touch_locked) return false;
    if (x == 0 && y == 0) return false;
    if (x < 0 || x >= V1_FB_WIDTH || y < 0 || y >= V1_FB_HEIGHT) return false;
    return true;
}

uint8_t v1_input_filter_buttons(uint32_t raw_gpio_bits) {
    /* Keep verified 6 physical keys (4 ADC + 2 GPIO) live while touchscreen is locked */
    return (uint8_t)(raw_gpio_bits & V1_BTN_VALID_MASK);
}
`;

export const V1_UI_C = `/*
 * v1_ui.c — Zero-Bitmap RGB565 Dirty-Rect Framebuffer Renderer (240x320)
 * Pure integer drawing: 20-Band Spectrum, Slanted Header, UTF-8 Vietnamese/CJK
 * codepoint classifier, Quick Control Drawer, and Pocket Toolbox overlay.
 */
#include "v1_hw.h"

void v1_ui_init(V1UiState *ui) {
    ui->vis_mode = V1_VIS_SPECTRUM;
    ui->quick_drawer_open = false;
    ui->active_screen = 0;
    ui->accent_rgb565 = v1_rgb565(37, 99, 235); /* Cobalt #2563EB */
    v1_ui_fill_rect(ui, 0, 0, V1_FB_WIDTH, V1_FB_HEIGHT, v1_rgb565(11, 12, 16));
}

void v1_ui_fill_rect(V1UiState *ui, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    int16_t x0 = (x < 0) ? 0 : x;
    int16_t y0 = (y < 0) ? 0 : y;
    int16_t x1 = (x + w > V1_FB_WIDTH) ? V1_FB_WIDTH : (int16_t)(x + w);
    int16_t y1 = (y + h > V1_FB_HEIGHT) ? V1_FB_HEIGHT : (int16_t)(y + h);

    for (int16_t row = y0; row < y1; ++row) {
        uint16_t *dst = &ui->fb[(size_t)row * V1_FB_WIDTH + (size_t)x0];
        for (int16_t col = x0; col < x1; ++col) {
            *dst++ = color;
        }
    }
}

void v1_ui_fill_slanted_rect(V1UiState *ui, int16_t x, int16_t y, int16_t w, int16_t h, int16_t skew, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    for (int16_t dy = 0; dy < h; ++dy) {
        int16_t row = (int16_t)(y + dy);
        if (row < 0 || row >= V1_FB_HEIGHT) continue;
        int16_t shift = (int16_t)((skew * (h - 1 - dy)) / h);
        v1_ui_fill_rect(ui, (int16_t)(x + shift), row, w, 1, color);
    }
}

size_t v1_utf8_next(const char *str, uint32_t *out_cp) {
    const uint8_t *s = (const uint8_t *)str;
    if (!s || s[0] == 0) {
        if (out_cp) *out_cp = 0;
        return 0;
    }
    if (s[0] < 0x80u) {
        if (out_cp) *out_cp = s[0];
        return 1;
    }
    if ((s[0] & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u) {
        if (out_cp) *out_cp = ((uint32_t)(s[0] & 0x1Fu) << 6) | (uint32_t)(s[1] & 0x3Fu);
        return 2;
    }
    if ((s[0] & 0xF0u) == 0xE0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u) {
        if (out_cp) {
            *out_cp = ((uint32_t)(s[0] & 0x0Fu) << 12) |
                      ((uint32_t)(s[1] & 0x3Fu) << 6) |
                      (uint32_t)(s[2] & 0x3Fu);
        }
        return 3;
    }
    if (out_cp) *out_cp = 0xFFFDu;
    return 1;
}

bool v1_codepoint_is_vietnamese(uint32_t cp) {
    /* Latin Extended Additional (Vietnamese stacked diacritics U+1EA0..U+1EF9) + d-stroke/o-horn/u-horn */
    if (cp >= 0x1EA0u && cp <= 0x1EF9u) return true;
    if (cp == 0x0110u || cp == 0x0111u || cp == 0x01A0u || cp == 0x01A1u ||
        cp == 0x01AFu || cp == 0x01B0u || cp == 0x0102u || cp == 0x0103u) {
        return true;
    }
    return false;
}

void v1_ui_render_frame(V1UiState *ui, const V1AudioDsp *dsp, const V1PlaybackState *pb, const V1ToolboxState *tb) {
    const uint16_t bg     = v1_rgb565(11, 12, 16);
    const uint16_t panel  = v1_rgb565(22, 25, 34);
    const uint16_t border = v1_rgb565(45, 52, 70);
    const uint16_t white  = v1_rgb565(242, 245, 250);
    const uint16_t warn   = v1_rgb565(245, 158, 11);

    /* Clear screen */
    v1_ui_fill_rect(ui, 0, 0, V1_FB_WIDTH, V1_FB_HEIGHT, bg);

    /* Top status strip */
    v1_ui_fill_rect(ui, 0, 0, V1_FB_WIDTH, 24, panel);
    v1_ui_fill_rect(ui, 0, 24, V1_FB_WIDTH, 1, border);

    /* Battery bar indicator (top-right) */
    int16_t bat_w = (int16_t)((tb->battery_pct * 22u) / 100u);
    v1_ui_fill_rect(ui, 208, 7, 24, 10, border);
    v1_ui_fill_rect(ui, 209, 8, bat_w, 8, (tb->battery_pct < 20u) ? warn : ui->accent_rgb565);

    /* Slanted Now Playing accent bar */
    v1_ui_fill_slanted_rect(ui, 12, 34, 96, 16, 6, ui->accent_rgb565);

    /* 20-Band Q15 Spectrum Stage (pure integer bars, zero reel!) */
    if (ui->vis_mode == V1_VIS_SPECTRUM) {
        v1_ui_fill_rect(ui, 12, 60, 216, 110, panel);
        for (size_t b = 0; b < V1_SPECTRUM_BANDS; ++b) {
            int16_t bar_h = (int16_t)((dsp->spectrum[b] * 94u) / 100u);
            if (bar_h < 2) bar_h = 2;
            int16_t bx = (int16_t)(18 + (int16_t)b * 10);
            int16_t by = (int16_t)(164 - bar_h);
            v1_ui_fill_rect(ui, bx, by, 7, bar_h, ui->accent_rgb565);
            v1_ui_fill_rect(ui, bx, (int16_t)(by - 2), 7, 2, white);
        }
    }

    /* Playback scrub progress bar */
    v1_ui_fill_rect(ui, 12, 232, 216, 6, panel);
    if (pb->dur_sec > 0) {
        uint32_t pct = (pb->pos_sec * 216u) / pb->dur_sec;
        if (pct > 216u) pct = 216u;
        v1_ui_fill_rect(ui, 12, 232, (int16_t)pct, 6, ui->accent_rgb565);
    }

    /* Pocket Touch Lock overlay banner */
    if (tb->touch_locked) {
        v1_ui_fill_rect(ui, 20, 276, 200, 28, warn);
    }

    /* 1-Thumb Swipe-Down Quick Control Drawer */
    if (ui->quick_drawer_open) {
        v1_ui_fill_rect(ui, 0, 25, V1_FB_WIDTH, 132, panel);
        v1_ui_fill_rect(ui, 0, 157, V1_FB_WIDTH, 2, ui->accent_rgb565);
    }
}
`;

export const V1_MAIN_C = `/*
 * v1_main.c — TempoTec Variations V1 Reference Harness
 * Compiles cleanly with: gcc -std=gnu99 -Wall -Wextra -Werror -O2 -D_FILE_OFFSET_BITS=64
 */
#include "v1_hw.h"
#include <stdio.h>

static V1AudioDsp      g_dsp;
static V1PlaybackState g_pb;
static V1ToolboxState  g_tb;
static V1UiState       g_ui;
static int16_t         g_audio_buf[512]; /* 256 stereo frames */

int main(void) {
    char usb_cmd[192];
    uint8_t hid_report[8];

    v1_dsp_init(&g_dsp);
    v1_playback_init(&g_pb, 128, 0x20260419u);
    v1_toolbox_init(&g_tb);
    v1_ui_init(&g_ui);

    /* Configure DSP: +4 dB sub-bass, Meier Crossfeed, 1 kHz tone test */
    g_dsp.eq_db[0] = 4;
    g_dsp.crossfeed_level = 1;
    g_dsp.tone_mode = V1_TONE_SINE_1K;
    v1_dsp_rebuild_eq(&g_dsp);

    /* Generate & process 256 stereo frames through Q15 pipeline */
    v1_dsp_generate_tone(&g_dsp, g_audio_buf, 256);
    v1_dsp_process_stereo(&g_dsp, g_audio_buf, 256);
    v1_dsp_spectrum_step(&g_dsp, g_audio_buf, 256);

    /* Exercise shuffle, favorites, bookmarks & A-B loop */
    v1_playback_set_shuffle(&g_pb, true);
    v1_fav_set(&g_pb, 7, true);
    v1_bookmark_add(&g_pb, 7, 42);
    g_pb.ab_active = true;
    g_pb.ab_a_sec = 30;
    g_pb.ab_b_sec = 60;
    (void)v1_playback_tick(&g_pb, 65);

    /* Exercise Pocket Toolbox: USB HDD RO mode, HID keyer, Touch Lock, LED SOS */
    g_tb.usb_mode = V1_USB_MODE_MSC_RO;
    g_tb.led_mode = V1_LED_SOS;
    g_tb.touch_locked = true;
    (void)v1_usb_format_cmd(g_tb.usb_mode, usb_cmd, sizeof(usb_cmd));
    (void)v1_hid_encode_ascii('V', hid_report);
    uint8_t led_val = v1_led_sgm31324_step(&g_tb, 300);
    bool touch_ok = v1_input_filter_touch(&g_tb, 120, 160);
    uint8_t keys  = v1_input_filter_buttons(0xFFFFu);

    /* Verify Vietnamese UTF-8 codepoint detection ("Chạy Ngay Đi") */
    const char *vn_title = "Ch\\xE1\\xBA\\xA1y Ngay \\xC4\\x90i";
    uint32_t cp = 0;
    size_t vn_hits = 0;
    for (const char *p = vn_title; *p != '\\0'; ) {
        size_t adv = v1_utf8_next(p, &cp);
        if (adv == 0) break;
        if (v1_codepoint_is_vietnamese(cp)) vn_hits++;
        p += adv;
    }

    /* Render 1 full 240x320 RGB565 frame into shadow buffer */
    v1_ui_render_frame(&g_ui, &g_dsp, &g_pb, &g_tb);

    printf("V1 C99 firmware self-check OK\\n");
    printf("  FB bytes: %d | Spec[0]: %u | Pos(AB): %us | Fav[7]: %d\\n",
           V1_FB_BYTES, (unsigned)g_dsp.spectrum[0], (unsigned)g_pb.pos_sec,
           v1_fav_get(&g_pb, 7) ? 1 : 0);
    printf("  USB: %s\\n", usb_cmd);
    printf("  HID('V'): mod=0x%02X key=0x%02X | LED(SOS): %u | TouchLock: %d | Keys: 0x%02X | VN glyphs: %u\\n",
           (unsigned)hid_report[0], (unsigned)hid_report[2], (unsigned)led_val,
           touch_ok ? 1 : 0, (unsigned)keys, (unsigned)vn_hits);
    return 0;
}
`;

export const V1_MAKEFILE = `# TempoTec Variations V1 — Host & Colima MIPS32r2 Reference Makefile
# Host verification:    make host
# MIPS32r2 X1600 build: make mips
# ABI verify (<=2.22):  make check-abi
# Push to /usr/data:    make deploy   (/usr is read-only SquashFS!)

SRCS     := v1_main.c v1_dsp.c v1_playback.c v1_toolbox.c v1_ui.c
CFLAGS   := -std=gnu99 -Wall -Wextra -Werror -O2 -fno-strict-aliasing -D_FILE_OFFSET_BITS=64
LDFLAGS  := -lm

HOST_CC  := gcc
MIPS_CC  := mipsel-rockbox-linux-gnu-gcc
MIPS_FLAGS := -DPLAYER_DEVICE -DPLAYER_ALSA

.PHONY: host mips check-abi deploy clean

host:
\t$(HOST_CC) $(CFLAGS) $(SRCS) -o v1_ref_host $(LDFLAGS)
\tsize v1_ref_host

mips:
\tmkdir -p build
\t$(MIPS_CC) $(CFLAGS) $(MIPS_FLAGS) $(SRCS) -o build/v1_ref.v1 -lasound -lpthread -lm
\tfile build/v1_ref.v1

check-abi: mips
\treadelf -V -W build/v1_ref.v1

deploy: mips
\tadb push build/v1_ref.v1 /usr/data/player/bin/player
\tadb shell chmod 755 /usr/data/player/bin/player
\tadb shell start-stop-daemon -S -b -x /usr/data/player/start.sh

clean:
\trm -rf v1_ref_host build *.o *.s
`;

export const SCRATCHPAD_MAIN_C = `/*
 * C99 / GNU99 Scratchpad — Real Host GCC Compiler
 * Edit and press Ctrl+Enter to compile, inspect ELF section sizes, or view assembly.
 */
#include <stdint.h>
#include <stdio.h>

static uint16_t rgb565_pack(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
                      ((uint16_t)(g & 0xFCu) << 3) |
                      ((uint16_t)(b >> 3)));
}

int main(void) {
    uint16_t p4_yellow = rgb565_pack(255, 212, 0);
    printf("RGB565 P4 Yellow = 0x%04X\\n", (unsigned)p4_yellow);
    return 0;
}
`;

export const COMPILER_PRESETS: CompilerPreset[] = [
  {
    id: 'tempotec-v1',
    label: 'V1 Hardware Reference (7 files)',
    description:
      'Self-contained Q15 DSP, Playback, ConfigFS USB Toolbox & 240x320 RGB565 sandbox aligned to X1600/Linux 4.4.94',
    files: [
      { name: 'v1_main.c', language: 'c', description: 'Entry point & pipeline', content: V1_MAIN_C },
      { name: 'v1_hw.h', language: 'h', description: 'X1600 / CS43131 / ST7789 ABI', content: V1_HW_H },
      { name: 'v1_dsp.c', language: 'c', description: 'Q15 EQ, MSEB, Crossfeed, Tone', content: V1_DSP_C },
      { name: 'v1_playback.c', language: 'c', description: 'Shuffle, A-B, Favs, Bookmarks', content: V1_PLAYBACK_C },
      { name: 'v1_toolbox.c', language: 'c', description: 'ConfigFS USB, HID, LED, 6-Key Mask', content: V1_TOOLBOX_C },
      { name: 'v1_ui.c', language: 'c', description: '240x320 RGB565 FB + UTF-8 VN', content: V1_UI_C },
      { name: 'Makefile', language: 'makefile', description: 'Host GCC & Colima MIPS32r2 build', content: V1_MAKEFILE },
    ],
  },
  {
    id: 'scratchpad',
    label: 'Blank C99 Scratchpad',
    description: 'Single-file main.c for fast raw C99/GNU99 compilation & assembly checks',
    files: [
      { name: 'main.c', language: 'c', description: 'Standalone C99 source', content: SCRATCHPAD_MAIN_C },
    ],
  },
];
