/* Pocket Security & Hardware-Research Toolkit Core Primitives (C99).
 *
 * Zero-dependency, host-testable engines sized for Ingenic X1600 (64 MB RAM):
 *   1. SHA-256 + Hex/ASCII line formatter   (Hex Viewer & Hash Verifier)
 *   2. RFC 6238 TOTP 6-digit generator      (Offline 2FA Vault, HMAC-SHA1 + Base32)
 *   3. 19 kHz Audio-to-IR NEC modulator     (Passive 3.5mm Dual-IR LED Remote Blaster)
 *   4. Audio Signal Generator               (Sine / Square / Pink Noise for amp/cable lab) */
#ifndef PLAYER_TOOLBOX_H
#define PLAYER_TOOLBOX_H

#include <stddef.h>
#include <stdint.h>

/* ---- 1. SHA-256 & Hex Viewer ---- */

typedef struct {
    uint32_t state[8];
    uint64_t total_len;
    uint8_t buf[64];
    size_t buf_len;
} v1_sha256_ctx_t;

void v1_sha256_init(v1_sha256_ctx_t *ctx);
void v1_sha256_update(v1_sha256_ctx_t *ctx, const uint8_t *data, size_t len);
void v1_sha256_final(v1_sha256_ctx_t *ctx, uint8_t out[32]);
void v1_sha256_final_hex(v1_sha256_ctx_t *ctx, char out_hex[65]);
int  v1_sha256_file_hex(const char *path, char out_hex[65]);

void v1_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
void v1_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);

/* Formats up to 8 bytes (fits 240px LCD cleanly) as: "00000000  46 4C ...  |FL...|" */
void v1_hex_format_line(uint32_t offset, const uint8_t *bytes, size_t n,
                        char *out, size_t out_cap);

/* ---- 2. Offline RFC 6238 TOTP (6-digit, 30s default step) ---- */

/* Decodes RFC 4648 Base32 (ignores spaces/hyphens, case-insensitive).
 * Returns decoded byte count, or -1 on invalid input/overflow. */
int v1_base32_decode(const char *b32, uint8_t *out, size_t out_cap);

/* Generates a 6-digit TOTP code for `unix_sec` (step_sec typically 30).
 * Returns 0..999999 on success, or -1 on error. */
int v1_totp_generate(const uint8_t *secret, size_t secret_len,
                     uint64_t unix_sec, uint32_t step_sec);

/* Minimum Unix timestamp considered a synced real-world clock (2023-11-14).
 * X1600E has no battery-backed RTC, so boot time defaults to 1970 until
 * synced over Wi-Fi/NTP or ADB. */
#define V1_TOTP_MIN_VALID_EPOCH 1700000000LL
int v1_totp_clock_valid(int64_t unix_sec);

/* Offline 2FA Vault entries loaded from /card/vault.txt.
 * Accepted line formats (blank lines and '#' comments ignored):
 *   1. Pipe or tab delimited:
 *        Label | BASE32SECRET [| Issuer [| QR Payload [| QR Title]]]
 *   2. Standard otpauth://totp/ URI:
 *        otpauth://totp/Label?secret=BASE32SECRET[&issuer=Issuer] */
#define V1_VAULT_MAX_ENTRIES 16

typedef struct {
    char label[32];
    char issuer[24];
    char b32_secret[64];
    char qr_title[28];
    char qr_payload[64]; /* QR v3-L supports up to V1_QR_MAX_BYTES (53) bytes */
} v1_vault_entry_t;

int v1_vault_parse(const char *text, v1_vault_entry_t *out, int max_out);
/* Loads <card_root>/vault.txt. Returns parsed entry count (>= 0), or -1 if file cannot be opened. */
int v1_vault_load_card(const char *card_root, v1_vault_entry_t *out, int max_out);

/* ---- 3. Audio-to-IR Stereo Half-Carrier Modulator & Preset Library ---- */

typedef enum {
    V1_IR_NEC = 0,     /* 38 kHz optical -> 19 kHz inverted stereo L/-R */
    V1_IR_NEC_EXT = 1, /* 16-bit address NEC (Samsung/Epson/BenQ), 19 kHz L/-R */
    V1_IR_SIRC12 = 2,  /* Sony 12-bit SIRC, 40 kHz optical -> 20 kHz L/-R */
    V1_IR_RC5 = 3      /* Philips RC-5 Manchester, 36 kHz optical -> 18 kHz L/-R */
} v1_ir_proto_t;

typedef enum {
    V1_IR_CAT_ALL = 0,
    V1_IR_CAT_TV = 1,
    V1_IR_CAT_PROJ = 2
} v1_ir_cat_t;

typedef struct {
    const char *name;
    const char *group;    /* brand label shown on LCD */
    v1_ir_cat_t category; /* TV or Projector */
    v1_ir_proto_t proto;
    uint16_t address;
    uint8_t command;
    unsigned audio_hz;    /* 18000 (RC5), 19000 (NEC/NEC16), or 20000 (SIRC) */
    unsigned optical_hz;  /* 36000 (RC5), 38000 (NEC/NEC16), or 40000 (SIRC) */
} v1_ir_preset_t;

int v1_ir_preset_count(void);
const v1_ir_preset_t *v1_ir_preset_get(int idx);
const char *v1_ir_proto_name(v1_ir_proto_t proto);
const char *v1_ir_cat_name(v1_ir_cat_t cat);
int v1_ir_preset_count_cat(v1_ir_cat_t cat);
int v1_ir_preset_index_in_cat(v1_ir_cat_t cat, int pos);
int v1_ir_is_power_preset(const v1_ir_preset_t *p);
int v1_ir_sweep_power_indices(v1_ir_cat_t cat, int *out_indices, int max_out);

/* Flipper Zero .ir custom preset loaded from /card/ir/ */
typedef struct {
    char name[32];
    char group[20];
    v1_ir_cat_t category;
    v1_ir_proto_t proto;
    uint16_t address;
    uint8_t command;
    unsigned audio_hz;
    unsigned optical_hz;
} v1_ir_custom_t;

void v1_ir_custom_as_preset(const v1_ir_custom_t *c, v1_ir_preset_t *out);
int v1_ir_parse_flipper(const char *text, v1_ir_custom_t *out, int max_out);
int v1_ir_load_card_dir(const char *card_root, v1_ir_custom_t *out, int max_out);

/* Returns stereo sample frames required for a 32-bit NEC IR frame at `rate_hz`
 * (typically 48000 or 96000 Hz; L/R inverted 19 kHz drives a passive dual-IR
 * LED plug at 38 kHz optical pulse rate). */
unsigned v1_ir_nec_frames(unsigned rate_hz);

/* Synthesizes an NEC IR burst (address, command) into interleaved stereo S16
 * (L = +carrier, R = -carrier -> 2x differential voltage & doubled 38 kHz LED
 * flash frequency across anti-parallel IR LEDs). Returns frames written, or 0. */
unsigned v1_ir_nec_modulate(uint8_t address, uint8_t command, unsigned rate_hz,
                            int16_t *stereo_out, unsigned cap_frames);

/* Synthesizes a 16-bit extended NEC burst at 19 kHz inverted stereo L/-R. */
unsigned v1_ir_nec_ext_modulate(uint16_t addr16, uint8_t command, unsigned rate_hz,
                                int16_t *stereo_out, unsigned cap_frames);

/* Synthesizes a Sony SIRC 12-bit 3-repeat burst at 20 kHz inverted stereo L/-R. */
unsigned v1_ir_sirc12_frames(unsigned rate_hz);
unsigned v1_ir_sirc12_modulate(uint8_t addr5, uint8_t cmd7, unsigned rate_hz,
                               int16_t *stereo_out, unsigned cap_frames);

/* Synthesizes a Philips RC-5 14-bit Manchester 2-repeat burst at 18 kHz L/-R. */
unsigned v1_ir_rc5_frames(unsigned rate_hz);
unsigned v1_ir_rc5_modulate(uint8_t addr5, uint8_t cmd6, unsigned rate_hz,
                            int16_t *stereo_out, unsigned cap_frames);

/* Preset-aware frame sizing and burst modulation (48 kHz or 96 kHz). */
unsigned v1_ir_preset_frames(const v1_ir_preset_t *p, unsigned rate_hz);
unsigned v1_ir_modulate_preset(const v1_ir_preset_t *p, unsigned rate_hz,
                               int16_t *stereo_out, unsigned cap_frames);

/* Fills `n_bars` (0..100) representing the mark/space burst envelope for LCD display. */
void v1_ir_burst_envelope(const v1_ir_preset_t *p, uint8_t *bars, unsigned n_bars);

/* ---- 4. Audio Lab Signal & Sweep Generator (Sine / Square / Pink / Log Sweep) ---- */

typedef enum {
    V1_SIG_SINE = 0,
    V1_SIG_SQUARE = 1,
    V1_SIG_PINK = 2,
    V1_SIG_SWEEP = 3
} v1_sig_wave_t;

typedef struct {
    v1_sig_wave_t wave;
    unsigned rate_hz;
    unsigned freq_hz;
    int amp;                 /* peak 0..32767 */
    int invert_r;            /* 0: L=R, 1: L=-R (inv), 2: L-only, 3: R-only */
    unsigned sweep_start_hz; /* default 20 Hz */
    unsigned sweep_end_hz;   /* default 20000 Hz */
    unsigned sweep_frames;   /* total frames per log sweep cycle */
    unsigned sweep_pos;      /* current frame inside sweep cycle */
    double phase;            /* normalized 0..1 */
    uint32_t rng;            /* xorshift32 state */
    double b0, b1, b2;       /* Paul Kellet 3-pole pinking filter state */
} v1_siggen_t;

void v1_siggen_init(v1_siggen_t *g, v1_sig_wave_t wave, unsigned rate_hz,
                    unsigned freq_hz, int amp);
void v1_siggen_set_phase_invert(v1_siggen_t *g, int channel_mode);
void v1_siggen_set_sweep(v1_siggen_t *g, unsigned f_start_hz, unsigned f_end_hz,
                         unsigned sweep_ms);
void v1_siggen_fill(v1_siggen_t *g, int16_t *stereo_out, unsigned frames);

/* ---- 5. Zero-Dependency QR Code Version 3-L (29x29, up to 53 UTF-8 bytes) ---- */

#define V1_QR_SIZE 29
#define V1_QR_MAX_BYTES 53

/* Encodes `text` into a 29x29 binary matrix (1 = dark module, 0 = light module).
 * Returns V1_QR_SIZE (29) on success, or 0 if text is NULL, empty, or > 53 bytes. */
int v1_qr_encode(const char *text, uint8_t out_modules[V1_QR_SIZE * V1_QR_SIZE]);

/* ---- 6. Read-Only Rescue ISO / .img Scanner (/card/iso/) ---- */

#define V1_ISO_MAX_ENTRIES 16

typedef struct {
    char     name[64];
    char     path[256];
    uint64_t size_bytes;
    int      is_iso; /* 1 = .iso (CD-ROM LUN), 0 = .img (Read-Only Disk LUN) */
} v1_iso_entry_t;

/* Strict filename check: [A-Za-z0-9._-]+ ending in .iso or .img, no traversal. */
int v1_iso_validate_name(const char *name);

/* Scans <card_root>/iso for regular .iso/.img files (skips symlinks), sorted. */
int v1_iso_scan_dir(const char *card_root, v1_iso_entry_t *out, int max_out);

#endif
