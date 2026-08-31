/*
 * v1_dac.c — Dual CS43131 low-level I2C register probe, initialization, and
 *            UAC2 asynchronous USB DAC streaming engine.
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

static const uint32_t k_uac2_rates[V1_UAC2_NUM_RATES] = {
    44100u,
    48000u,
    88200u,
    96000u,
    176400u,
    192000u,
    352800u,
    384000u
};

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

static uint8_t filter_reg_val(v1_dac_filter_t filter)
{
    if (filter == V1_DAC_FILT_SLOW)
        return 0x06u; /* Slow roll-off minimum phase */
    if (filter == V1_DAC_FILT_NOS)
        return 0x0Eu; /* Non-oversampling direct path */
    return 0x02u;     /* Fast roll-off minimum phase */
}

size_t v1_dac_build_init_sequence(v1_dac_filter_t filter, uint8_t init_atten_steps,
                                  v1_dac_reg_op_t *ops, size_t max_ops)
{
    uint8_t filt_reg = filter_reg_val(filter);
    uint8_t vol = init_atten_steps > V1_UAC2_VOL_MAX_STEPS
                ? (uint8_t)V1_UAC2_VOL_MAX_STEPS : init_atten_steps;

    const v1_dac_reg_op_t seq[] = {
        { CS43131_REG_PDN_CTL,       0xFEu }, /* Hold HP/ASP powered down during clock cfg */
        { CS43131_REG_SYSCLK_CTL_1,  0x03u }, /* MCLK_INT enabled, auto-div */
        { CS43131_REG_PCM_SIG_CTL,   0x00u }, /* PCM path active, no DSD/DOP */
        { CS43131_REG_PCM_FILT_OPT,  filt_reg },
        { CS43131_REG_PCM_VOL_A,     vol },
        { CS43131_REG_PCM_VOL_B,     vol },
        { CS43131_REG_CLASS_H_CTL,   0x1Eu }, /* Adaptive Class-H rail tracking */
        { CS43131_REG_HP_OUT_CTL_1,  0x00u }, /* Unclamp headset output (Low gain) */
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

static int dac_apply_dual_ops(const v1_dac_reg_op_t *ops, size_t n, int allow_raw_write)
{
    if (!ops || n == 0)
        return -1;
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

int v1_dac_init_dual_i2c(v1_dac_filter_t filter, uint8_t init_atten_steps, int allow_raw_write)
{
    v1_dac_probe_t probe;
    if (v1_dac_probe_dual(&probe) != 0)
        return -1;

    v1_dac_reg_op_t ops[12];
    size_t n = v1_dac_build_init_sequence(filter, init_atten_steps, ops, 12);
    return dac_apply_dual_ops(ops, n, allow_raw_write);
}

/* =========================================================================
 * UAC2 Asynchronous USB DAC Streaming Engine
 * ========================================================================= */

const uint32_t *v1_uac2_supported_rates(size_t *out_count)
{
    if (out_count)
        *out_count = V1_UAC2_NUM_RATES;
    return k_uac2_rates;
}

int v1_uac2_rate_valid(uint32_t sample_rate_hz)
{
    for (size_t i = 0; i < V1_UAC2_NUM_RATES; i++) {
        if (k_uac2_rates[i] == sample_rate_hz)
            return 1;
    }
    return 0;
}

uint32_t v1_uac2_next_sample_rate(uint32_t current_hz, int dir)
{
    size_t idx = 0;
    int found = 0;
    for (size_t i = 0; i < V1_UAC2_NUM_RATES; i++) {
        if (k_uac2_rates[i] == current_hz) {
            idx = i;
            found = 1;
            break;
        }
    }
    if (!found)
        return V1_UAC2_DEFAULT_RATE_HZ;
    if (dir >= 0)
        idx = (idx + 1u) % V1_UAC2_NUM_RATES;
    else
        idx = (idx + V1_UAC2_NUM_RATES - 1u) % V1_UAC2_NUM_RATES;
    return k_uac2_rates[idx];
}

uint32_t v1_uac2_calc_async_feedback(uint32_t sample_rate_hz)
{
    /* USB 2.0 High-Speed UAC2 async feedback: 16.16 samples per 125us microframe (8000 Hz) */
    uint64_t scaled = ((uint64_t)sample_rate_hz << 16) + 4000u;
    return (uint32_t)(scaled / 8000u);
}

int v1_uac2_volume_db_x10(uint8_t atten_steps)
{
    uint8_t clamped = atten_steps > V1_UAC2_VOL_MAX_STEPS
                    ? (uint8_t)V1_UAC2_VOL_MAX_STEPS : atten_steps;
    return -((int)clamped * V1_UAC2_VOL_STEP_DB_X10);
}

int v1_uac2_build_rate_ops(uint32_t sample_rate_hz, v1_dac_reg_op_t ops[2])
{
    if (!ops || !v1_uac2_rate_valid(sample_rate_hz))
        return -1;

    uint8_t clk_reg = 0x02u; /* 22.5792 MHz family (44.1k multiples) */
    uint8_t sig_reg = 0x00u; /* Single-speed PCM (44.1/48k) */

    switch (sample_rate_hz) {
    case 44100u:  clk_reg = 0x02u; sig_reg = 0x00u; break;
    case 48000u:  clk_reg = 0x03u; sig_reg = 0x00u; break;
    case 88200u:  clk_reg = 0x12u; sig_reg = 0x04u; break;
    case 96000u:  clk_reg = 0x13u; sig_reg = 0x04u; break;
    case 176400u: clk_reg = 0x22u; sig_reg = 0x08u; break;
    case 192000u: clk_reg = 0x23u; sig_reg = 0x08u; break;
    case 352800u: clk_reg = 0x32u; sig_reg = 0x0Cu; break;
    case 384000u: clk_reg = 0x33u; sig_reg = 0x0Cu; break;
    default:      return -1;
    }

    ops[0].reg = CS43131_REG_SYSCLK_CTL_1;
    ops[0].val = clk_reg;
    ops[1].reg = CS43131_REG_PCM_SIG_CTL;
    ops[1].val = sig_reg;
    return 0;
}

size_t v1_uac2_build_volume_ops(uint8_t atten_steps, v1_dac_reg_op_t ops[2])
{
    if (!ops)
        return 0;
    uint8_t clamped = atten_steps > V1_UAC2_VOL_MAX_STEPS
                    ? (uint8_t)V1_UAC2_VOL_MAX_STEPS : atten_steps;
    ops[0].reg = CS43131_REG_PCM_VOL_A;
    ops[0].val = clamped;
    ops[1].reg = CS43131_REG_PCM_VOL_B;
    ops[1].val = clamped;
    return 2u;
}

void v1_uac2_init(v1_uac2_state_t *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof *st);
    st->mode = V1_UAC2_OFF;
    st->sample_rate_hz = V1_UAC2_DEFAULT_RATE_HZ;
    st->bit_depth = 32u;
    st->async_feedback_q16 = v1_uac2_calc_async_feedback(st->sample_rate_hz);
    st->filter = V1_DAC_FILT_FAST;
    st->gain_high = 0;
    st->hw_vol_steps = V1_UAC2_VOL_DEFAULT_STEPS;
    st->passthrough_vol = 1;
    st->host_connected = 0;
    st->simulated = 1;
    st->hw_i2c_applied = 0;
    st->gadget_bound = 0;
    st->packet_count = 0;
    st->xrun_count = 0;

    v1_dac_reg_op_t rate_ops[2];
    if (v1_uac2_build_rate_ops(st->sample_rate_hz, rate_ops) == 0) {
        st->last_clk_reg = rate_ops[0].val;
        st->last_sig_reg = rate_ops[1].val;
    }
    st->last_filt_reg = filter_reg_val(st->filter);
    st->last_hp_ctl_reg = 0x00u;
}

int v1_uac2_set_mode(v1_uac2_state_t *st, int enable_stream, int allow_raw_write)
{
    if (!st)
        return -1;
    if (!enable_stream) {
        st->mode = V1_UAC2_OFF;
        st->host_connected = 0;
        st->hw_i2c_applied = 0;
        st->gadget_bound = 0;
        st->simulated = 1;
        st->async_feedback_q16 = v1_uac2_calc_async_feedback(st->sample_rate_hz);
        return 0;
    }

    if (v1_dac_init_dual_i2c(st->filter, st->hw_vol_steps, allow_raw_write) != 0)
        return -1;

    v1_dac_reg_op_t rate_ops[2];
    if (v1_uac2_build_rate_ops(st->sample_rate_hz, rate_ops) == 0) {
        st->last_clk_reg = rate_ops[0].val;
        st->last_sig_reg = rate_ops[1].val;
        (void)dac_apply_dual_ops(rate_ops, 2u, allow_raw_write);
    }

    v1_dac_reg_op_t vol_ops[2];
    v1_uac2_build_volume_ops(st->hw_vol_steps, vol_ops);
    (void)dac_apply_dual_ops(vol_ops, 2u, allow_raw_write);

#ifdef PLAYER_DEVICE
    st->hw_i2c_applied = allow_raw_write ? 1 : 0;
#else
    st->hw_i2c_applied = 0;
#endif
    /* No configfs uac_sa gadget or ALSA capture pump is bound here yet. */
    st->gadget_bound = 0;
    st->host_connected = st->gadget_bound ? 1 : 0;
    st->simulated = (st->gadget_bound && st->hw_i2c_applied) ? 0 : 1;
    st->mode = (st->hw_vol_steps >= V1_UAC2_VOL_MAX_STEPS)
             ? V1_UAC2_MUTED : V1_UAC2_STREAMING;
    st->async_feedback_q16 = v1_uac2_calc_async_feedback(st->sample_rate_hz);
    return 0;
}

int v1_uac2_set_sample_rate(v1_uac2_state_t *st, uint32_t sample_rate_hz, int allow_raw_write)
{
    if (!st || !v1_uac2_rate_valid(sample_rate_hz))
        return -1;

    v1_dac_reg_op_t ops[2];
    if (v1_uac2_build_rate_ops(sample_rate_hz, ops) != 0)
        return -1;

    if (dac_apply_dual_ops(ops, 2u, allow_raw_write) != 0)
        return -1;

    st->sample_rate_hz = sample_rate_hz;
    st->last_clk_reg = ops[0].val;
    st->last_sig_reg = ops[1].val;
    st->async_feedback_q16 = v1_uac2_calc_async_feedback(sample_rate_hz);
    return 0;
}

int v1_uac2_set_hw_volume(v1_uac2_state_t *st, uint8_t atten_steps, int allow_raw_write)
{
    if (!st)
        return -1;
    uint8_t clamped = atten_steps > V1_UAC2_VOL_MAX_STEPS
                    ? (uint8_t)V1_UAC2_VOL_MAX_STEPS : atten_steps;

    v1_dac_reg_op_t ops[2];
    size_t n = v1_uac2_build_volume_ops(clamped, ops);
    if (dac_apply_dual_ops(ops, n, allow_raw_write) != 0)
        return -1;

    st->hw_vol_steps = clamped;
    if (st->mode == V1_UAC2_STREAMING && clamped >= V1_UAC2_VOL_MAX_STEPS)
        st->mode = V1_UAC2_MUTED;
    else if (st->mode == V1_UAC2_MUTED && clamped < V1_UAC2_VOL_MAX_STEPS)
        st->mode = V1_UAC2_STREAMING;
    return 0;
}

int v1_uac2_set_filter(v1_uac2_state_t *st, v1_dac_filter_t filter, int allow_raw_write)
{
    if (!st)
        return -1;
    if (filter != V1_DAC_FILT_FAST && filter != V1_DAC_FILT_SLOW && filter != V1_DAC_FILT_NOS)
        return -1;

    v1_dac_reg_op_t op = { CS43131_REG_PCM_FILT_OPT, filter_reg_val(filter) };
    if (dac_apply_dual_ops(&op, 1u, allow_raw_write) != 0)
        return -1;

    st->filter = filter;
    st->last_filt_reg = op.val;
    return 0;
}

int v1_uac2_set_gain(v1_uac2_state_t *st, int high_gain, int allow_raw_write)
{
    if (!st)
        return -1;
    uint8_t reg_val = high_gain ? 0x02u : 0x00u; /* 2.0 Vrms vs 1.0 Vrms HP gain */
    v1_dac_reg_op_t op = { CS43131_REG_HP_OUT_CTL_1, reg_val };
    if (dac_apply_dual_ops(&op, 1u, allow_raw_write) != 0)
        return -1;

    st->gain_high = high_gain ? 1 : 0;
    st->last_hp_ctl_reg = reg_val;
    return 0;
}

void v1_uac2_tick(v1_uac2_state_t *st, uint32_t elapsed_ms)
{
    if (!st || elapsed_ms == 0)
        return;
    if (st->mode != V1_UAC2_STREAMING && st->mode != V1_UAC2_MUTED)
        return;

    /* High-Speed USB 2.0: 8 microframes per millisecond */
    st->packet_count += elapsed_ms * 8u;

    /* Deterministic +/-2 LSB async clock recovery oscillation around nominal 16.16 FB */
    static const int8_t drift_lut[8] = { 0, 1, 2, 1, 0, -1, -2, -1 };
    uint32_t nominal = v1_uac2_calc_async_feedback(st->sample_rate_hz);
    int8_t delta = drift_lut[(st->packet_count >> 6) & 7u];
    st->async_feedback_q16 = (uint32_t)((int32_t)nominal + delta);
}
