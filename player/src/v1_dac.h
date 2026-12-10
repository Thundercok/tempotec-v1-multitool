/*
 * v1_dac.h — Low-level I2C register inspection & initialization routines for the
 *            dual Cirrus Logic CS43131 DACs on TempoTec V1 (/dev/i2c-3, 0x30 & 0x33).
 *
 * Safety contract (HANDOFF.md):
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

typedef enum {
    V1_DAC_FILT_FAST = 0,
    V1_DAC_FILT_SLOW = 1,
    V1_DAC_FILT_NOS  = 2
} v1_dac_filter_t;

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

#endif /* PLAYER_V1_DAC_H */
