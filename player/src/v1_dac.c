/*
 * v1_dac.c — Dual CS43131 low-level I2C register probe & initialization routines.
 *
 * Wire framing confirmed on TempoTec V1 (docs/hardware.md, 2026-12-02):
 *   Bus: /dev/i2c-3 (bit-banged), addresses 0x30 (Left) and 0x33 (Right).
 *   Register frame: [addr23:16, addr15:8, addr7:0, 0x00] (4-byte padded layout).
 *   Device ID at 0x010000..0x010002 reads 43 13 10 on both chips.
 */
#include "v1_dac.h"

#include <string.h>

#ifdef PLAYER_DEVICE
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

void v1_dac_encode_reg_hdr(uint32_t reg24, uint8_t out_hdr[4])
{
    out_hdr[0] = (uint8_t)((reg24 >> 16) & 0xFFu);
    out_hdr[1] = (uint8_t)((reg24 >> 8) & 0xFFu);
    out_hdr[2] = (uint8_t)(reg24 & 0xFFu);
    out_hdr[3] = 0x00u; /* mandatory pad byte per cs43130.c / V1 confirmation */
}

int v1_dac_read_reg(uint8_t i2c_addr, uint32_t reg24, uint8_t *out_val)
{
    if (!out_val)
        return -1;

#ifdef PLAYER_DEVICE
    int fd = open(V1_DAC_I2C_BUS_PATH, O_RDWR);
    if (fd < 0)
        return -1;

    uint8_t hdr[4];
    uint8_t val = 0;
    v1_dac_encode_reg_hdr(reg24, hdr);

    struct i2c_msg msgs[2];
    msgs[0].addr  = i2c_addr;
    msgs[0].flags = 0;
    msgs[0].len   = 4;
    msgs[0].buf   = hdr;

    msgs[1].addr  = i2c_addr;
    msgs[1].flags = I2C_M_RD;
    msgs[1].len   = 1;
    msgs[1].buf   = &val;

    struct i2c_rdwr_ioctl_data rdwr;
    rdwr.msgs  = msgs;
    rdwr.nmsgs = 2;

    int rc = ioctl(fd, I2C_RDWR, &rdwr);
    close(fd);
    if (rc < 0)
        return -1;
    *out_val = val;
    return 0;
#else
    /* Host simulator: return confirmed TempoTec V1 CS43131 baseline register values */
    if (i2c_addr != V1_DAC_ADDR_LEFT && i2c_addr != V1_DAC_ADDR_RIGHT)
        return -1;
    switch (reg24) {
    case CS43131_REG_DEVID_AB:      *out_val = 0x43u; return 0;
    case CS43131_REG_DEVID_CD:      *out_val = 0x13u; return 0;
    case CS43131_REG_DEVID_E:       *out_val = 0x10u; return 0;
    case CS43131_REG_REV_ID:        *out_val = 0xA1u; return 0;
    case CS43131_REG_PCM_FILT_OPT:  *out_val = 0x02u; return 0;
    case CS43131_REG_PCM_VOL_A:     *out_val = 0x30u; return 0; /* -24 dB */
    case CS43131_REG_HPDETECT_CTRL: *out_val = 0x04u; return 0;
    case CS43131_REG_HPDETECT_STAT: *out_val = 0x20u; return 0;
    default:                        *out_val = 0x00u; return 0;
    }
#endif
}

static void probe_one(uint8_t addr, v1_dac_chip_info_t *chip)
{
    memset(chip, 0, sizeof *chip);
    chip->addr = addr;

    if (v1_dac_read_reg(addr, CS43131_REG_DEVID_AB, &chip->devid[0]) != 0 ||
        v1_dac_read_reg(addr, CS43131_REG_DEVID_CD, &chip->devid[1]) != 0 ||
        v1_dac_read_reg(addr, CS43131_REG_DEVID_E,  &chip->devid[2]) != 0) {
        chip->present = 0;
        return;
    }

    chip->present = (chip->devid[0] == 0x43u && chip->devid[1] == 0x13u) ? 1 : 0;
    (void)v1_dac_read_reg(addr, CS43131_REG_REV_ID, &chip->rev_id);
    (void)v1_dac_read_reg(addr, CS43131_REG_HPDETECT_CTRL, &chip->hp_ctrl);
    (void)v1_dac_read_reg(addr, CS43131_REG_HPDETECT_STAT, &chip->hp_stat);
    (void)v1_dac_read_reg(addr, CS43131_REG_PCM_FILT_OPT, &chip->pcm_filt);
    (void)v1_dac_read_reg(addr, CS43131_REG_PCM_VOL_A, &chip->pcm_vol_a);
}

int v1_dac_probe_dual(v1_dac_probe_t *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof *out);
#ifdef PLAYER_DEVICE
    out->simulated = 0;
#else
    out->simulated = 1;
#endif
    probe_one(V1_DAC_ADDR_LEFT, &out->left);
    probe_one(V1_DAC_ADDR_RIGHT, &out->right);
    out->bus_ok = (out->left.present || out->right.present) ? 1 : 0;
    return out->bus_ok ? 0 : -1;
}

size_t v1_dac_build_init_sequence(v1_dac_filter_t filter, uint8_t init_atten_steps,
                                  v1_dac_reg_op_t *ops, size_t max_ops)
{
    uint8_t filt_reg = 0x02u; /* Fast roll-off minimum phase */
    if (filter == V1_DAC_FILT_SLOW)
        filt_reg = 0x06u;
    else if (filter == V1_DAC_FILT_NOS)
        filt_reg = 0x0Eu;

    const v1_dac_reg_op_t seq[] = {
        { CS43131_REG_PDN_CTL,       0xFEu }, /* Hold HP/ASP powered down during clock cfg */
        { CS43131_REG_SYSCLK_CTL_1,  0x03u }, /* MCLK_INT enabled, auto-div */
        { CS43131_REG_PCM_SIG_CTL,   0x00u }, /* PCM path active, no DSD/DOP */
        { CS43131_REG_PCM_FILT_OPT,  filt_reg },
        { CS43131_REG_PCM_VOL_A,     init_atten_steps },
        { CS43131_REG_PCM_VOL_B,     init_atten_steps },
        { CS43131_REG_CLASS_H_CTL,   0x1Eu }, /* Adaptive Class-H rail tracking */
        { CS43131_REG_HP_OUT_CTL_1,  0x00u }, /* Unclamp headset output */
        { CS43131_REG_PDN_CTL,       0x00u }, /* Power up ASP + HP stages */
    };

    size_t count = sizeof(seq) / sizeof(seq[0]);
    if (!ops || max_ops == 0)
        return count;
    size_t n = count < max_ops ? count : max_ops;
    memcpy(ops, seq, n * sizeof(v1_dac_reg_op_t));
    return n;
}

#ifdef PLAYER_DEVICE
static int dac_write_reg_raw(uint8_t i2c_addr, uint32_t reg24, uint8_t val)
{
    int fd = open(V1_DAC_I2C_BUS_PATH, O_RDWR);
    if (fd < 0)
        return -1;

    uint8_t buf[5];
    v1_dac_encode_reg_hdr(reg24, buf);
    buf[4] = val;

    struct i2c_msg msg;
    msg.addr  = i2c_addr;
    msg.flags = 0;
    msg.len   = 5;
    msg.buf   = buf;

    struct i2c_rdwr_ioctl_data rdwr;
    rdwr.msgs  = &msg;
    rdwr.nmsgs = 1;

    int rc = ioctl(fd, I2C_RDWR, &rdwr);
    close(fd);
    return rc < 0 ? -1 : 0;
}
#endif

int v1_dac_init_dual_i2c(v1_dac_filter_t filter, uint8_t init_atten_steps, int allow_raw_write)
{
    v1_dac_probe_t probe;
    if (v1_dac_probe_dual(&probe) != 0)
        return -1;

    v1_dac_reg_op_t ops[12];
    size_t n = v1_dac_build_init_sequence(filter, init_atten_steps, ops, 12);

    /* Guard against raw I2C writes conflicting with codec_cs43198_dual unless explicitly armed */
    if (!allow_raw_write)
        return 0;

#ifdef PLAYER_DEVICE
    static const uint8_t addrs[2] = { V1_DAC_ADDR_LEFT, V1_DAC_ADDR_RIGHT };
    for (size_t c = 0; c < 2; c++) {
        for (size_t i = 0; i < n; i++) {
            if (dac_write_reg_raw(addrs[c], ops[i].reg, ops[i].val) != 0)
                return -1;
        }
    }
    return 0;
#else
    (void)ops;
    (void)n;
    return 0;
#endif
}
