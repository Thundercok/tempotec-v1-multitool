/*
 * v1_dac.h — Dual Cirrus Logic CS43131 low-level I2C probe, initialization,
 *            and UAC2 asynchronous USB DAC streaming state machine for TempoTec V1
 *            (/dev/i2c-3, addresses 0x30 Left & 0x33 Right).
 *
 * Safety contract (CONTRIBUTING.md):
 *   Raw I2C writes can conflict with the running kernel codec driver (codec_cs43198_dual).
 *   Probing/reading is always safe; raw I2C writes require explicit allow_raw_write=1.
 */
#ifndef PLAYER_V1_DAC_H
#define PLAYER_V1_DAC_H

#include <stddef.h>
#include <stdint.h>

#define V1_DAC_I2C_BUS_PATH  "/dev/i2c-3"
#define V1_DAC_ADDR_LEFT     0x30u
#define V1_DAC_ADDR_RIGHT    0x33u

/* Confirmed CS43131 24-bit register addresses (padded 4-byte wire framing) */
#define CS43131_REG_DEVID_AB       0x010000u
#define CS43131_REG_DEVID_CD       0x010001u
#define CS43131_REG_DEVID_E        0x010002u
#define CS43131_REG_REV_ID         0x010003u
#define CS43131_REG_SYSCLK_CTL_1   0x010006u
#define CS43131_REG_PDN_CTL        0x020000u
#define CS43131_REG_PCM_SIG_CTL    0x040000u
#define CS43131_REG_PCM_FILT_OPT   0x040002u
#define CS43131_REG_PCM_VOL_A      0x040004u
#define CS43131_REG_PCM_VOL_B      0x040005u
#define CS43131_REG_CLASS_H_CTL    0x050000u
#define CS43131_REG_HP_OUT_CTL_1   0x060000u
#define CS43131_REG_HPDETECT_CTRL  0x0D0000u
#define CS43131_REG_HPDETECT_STAT  0x0D0001u

/* UAC2 USB DAC PCM sample rate and CS43131 hardware passthrough volume constants */
#define V1_UAC2_NUM_RATES          8u
#define V1_UAC2_DEFAULT_RATE_HZ    44100u
#define V1_UAC2_VOL_MAX_STEPS      192u /* 192 * 0.5 dB = -96.0 dB (hardware mute) */
#define V1_UAC2_VOL_DEFAULT_STEPS  48u  /*  48 * 0.5 dB = -24.0 dB */
#define V1_UAC2_VOL_STEP_DB_X10    5    /* 0.5 dB per attenuation step */

typedef enum {
    V1_DAC_FILT_FAST = 0,
    V1_DAC_FILT_SLOW = 1,
    V1_DAC_FILT_NOS  = 2
} v1_dac_filter_t;

typedef enum {
    V1_UAC2_OFF       = 0,
    V1_UAC2_ARMED     = 1,
    V1_UAC2_STREAMING = 2,
    V1_UAC2_MUTED     = 3
} v1_uac2_mode_t;

typedef struct {
    uint32_t reg;
    uint8_t  val;
} v1_dac_reg_op_t;

typedef struct {
    uint8_t addr;
    int     present;
    uint8_t devid[3];      /* Expects 0x43, 0x13, 0x10 */
    uint8_t rev_id;
    uint8_t hp_ctrl;       /* 0x0D0000 */
    uint8_t hp_stat;       /* 0x0D0001 */
    uint8_t pcm_filt;      /* 0x040002 */
    uint8_t pcm_vol_a;     /* 0x040004 (0.5 dB attenuation steps) */
} v1_dac_chip_info_t;

typedef struct {
    int                simulated;
    int                bus_ok;
    v1_dac_chip_info_t left;
    v1_dac_chip_info_t right;
} v1_dac_probe_t;

typedef struct {
    v1_uac2_mode_t  mode;
    uint32_t        sample_rate_hz;
    uint8_t         bit_depth;          /* 32-bit PCM container (24/32 active) */
    uint32_t        async_feedback_q16; /* 16.16 samples per 125us HS microframe */
    v1_dac_filter_t filter;
    int             gain_high;          /* 0 = Low (1.0 Vrms), 1 = High (2.0 Vrms) */
    uint8_t         hw_vol_steps;       /* 0..192 attenuation steps (0.5 dB/step) */
    int             passthrough_vol;    /* 1 = dual CS43131 lockstep HW attenuation */
    int             host_connected;     /* 1 = real USB host active on bound UAC2 gadget */
    int             simulated;          /* 1 = dry-run/simulated (no uac_sa gadget or raw I2C) */
    int             hw_i2c_applied;     /* 1 = raw CS43131 I2C writes actually issued on /dev/i2c-3 */
    int             gadget_bound;       /* 1 = configfs uac_sa gadget bound to UDC */
    uint32_t        packet_count;       /* Isochronous microframes processed */
    uint32_t        xrun_count;         /* Buffer underrun/overrun counter */
    uint8_t         last_clk_reg;       /* Staged CS43131 SYSCLK_CTL_1 value */
    uint8_t         last_sig_reg;       /* Staged CS43131 PCM_SIG_CTL value */
    uint8_t         last_filt_reg;      /* Staged CS43131 PCM_FILT_OPT value */
    uint8_t         last_hp_ctl_reg;    /* Staged CS43131 HP_OUT_CTL_1 value */
} v1_uac2_state_t;

/* Encodes the 4-byte padded CS43131 register address header (24-bit BE + 0x00 pad). */
void v1_dac_encode_reg_hdr(uint32_t reg24, uint8_t out_hdr[4]);

/* Safe read-only I2C register read on /dev/i2c-3 (returns 0 on success). */
int v1_dac_read_reg(uint8_t i2c_addr, uint32_t reg24, uint8_t *out_val);

/* Probes both CS43131 chips (0x30 Left, 0x33 Right) read-only. Never writes to I2C. */
int v1_dac_probe_dual(v1_dac_probe_t *out);

/* Builds the low-level CS43131 register initialization table for dual-mono operation. */
size_t v1_dac_build_init_sequence(v1_dac_filter_t filter, uint8_t init_atten_steps,
                                  v1_dac_reg_op_t *ops, size_t max_ops);

/*
 * Applies the low-level dual CS43131 I2C init sequence.
 * SAFETY GUARD: If allow_raw_write == 0, performs dry-run + read-only probe only
 * and NEVER sends I2C write transactions (protects live kernel ALSA driver).
 */
int v1_dac_init_dual_i2c(v1_dac_filter_t filter, uint8_t init_atten_steps, int allow_raw_write);

/* --- UAC2 Asynchronous USB DAC Suite (pure integer, zero float) --- */

/* Returns the immutable table of 8 supported PCM rates (44.1kHz..384kHz). */
const uint32_t *v1_uac2_supported_rates(size_t *out_count);

/* Returns 1 if sample_rate_hz is one of the 8 supported PCM rates, else 0. */
int v1_uac2_rate_valid(uint32_t sample_rate_hz);

/* Steps to the next (+1) or previous (-1) supported PCM rate with wrap-around. */
uint32_t v1_uac2_next_sample_rate(uint32_t current_hz, int dir);

/* Computes UAC2 High-Speed 16.16 async Isochronous feedback (samples / 125us uFrame). */
uint32_t v1_uac2_calc_async_feedback(uint32_t sample_rate_hz);

/* Converts CS43131 attenuation steps (0..192) to tenths of a dB (0..-960). */
int v1_uac2_volume_db_x10(uint8_t atten_steps);

/* Stages CS43131 SYSCLK_CTL_1 & PCM_SIG_CTL values for a PCM rate (44.1k..384k). */
int v1_uac2_build_rate_ops(uint32_t sample_rate_hz, v1_dac_reg_op_t ops[2]);

/* Stages dual-channel CS43131 PCM_VOL_A & PCM_VOL_B passthrough attenuation ops. */
size_t v1_uac2_build_volume_ops(uint8_t atten_steps, v1_dac_reg_op_t ops[2]);

/* Initializes UAC2 state to standby (44.1kHz, 32-bit, -24.0 dB HW passthrough). */
void v1_uac2_init(v1_uac2_state_t *st);

/* Enables or disables UAC2 asynchronous USB DAC streaming (guarded raw I2C). */
int v1_uac2_set_mode(v1_uac2_state_t *st, int enable_stream, int allow_raw_write);

/* Switches PCM sample rate (44.1kHz..384kHz) and updates clock/feedback registers. */
int v1_uac2_set_sample_rate(v1_uac2_state_t *st, uint32_t sample_rate_hz, int allow_raw_write);

/* Sets dual CS43131 lockstep hardware passthrough attenuation (0..192 steps). */
int v1_uac2_set_hw_volume(v1_uac2_state_t *st, uint8_t atten_steps, int allow_raw_write);

/* Updates CS43131 digital interpolation filter (Fast / Slow / NOS). */
int v1_uac2_set_filter(v1_uac2_state_t *st, v1_dac_filter_t filter, int allow_raw_write);

/* Updates CS43131 headphone output gain stage (0 = Low 1.0 Vrms, 1 = High 2.0 Vrms). */
int v1_uac2_set_gain(v1_uac2_state_t *st, int high_gain, int allow_raw_write);

/* Advances UAC2 async Isochronous SOF packet & feedback tracking by elapsed_ms. */
void v1_uac2_tick(v1_uac2_state_t *st, uint32_t elapsed_ms);

#endif /* PLAYER_V1_DAC_H */
