/* Host unit test for v1_display.c, v1_dac.c, and tools_ui.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "tools_ui.h"
#include "v1_dac.h"
#include "v1_display.h"

int main(void)
{
    /* 1. ST7789 Double-buffered DMA driver */
    assert(v1_display_open(NULL) == 0);
    v1_display_stats_t st;
    v1_display_get_stats(&st);
    assert(st.double_buffered == 1);
    assert(st.front_idx == 0 && st.back_idx == 1);

    v1_dma_desc_t desc;
    v1_disp_rect_t rect = { 10, 20, 109, 119 };
    assert(v1_display_build_dma_desc(&rect, 1, &desc) == 0);
    assert(desc.caset_cmd == ST7789_CMD_CASET);
    assert(desc.raset_cmd == ST7789_CMD_RASET);
    assert(desc.ramwr_cmd == ST7789_CMD_RAMWR);
    assert(desc.payload_bytes == 100u * 100u * 2u);

    uint16_t *back = v1_display_back_buffer();
    back[0] = 0x1234u;
    assert(v1_display_swap_dma(&rect) == 0);
    v1_display_get_stats(&st);
    assert(st.front_idx == 1 && st.back_idx == 0);
    assert(st.swap_count == 1 && st.partial_count == 1);
    assert(v1_display_front_buffer()[0] == 0x1234u);
    v1_display_close();

    /* 2. Dual CS43131 I2C probe & guarded init */
    uint8_t hdr[4];
    v1_dac_encode_reg_hdr(CS43131_REG_HPDETECT_STAT, hdr);
    assert(hdr[0] == 0x0Du && hdr[1] == 0x00u && hdr[2] == 0x01u && hdr[3] == 0x00u);

    v1_dac_probe_t probe;
    assert(v1_dac_probe_dual(&probe) == 0);
    assert(probe.left.present == 1 && probe.right.present == 1);
    assert(probe.left.devid[0] == 0x43u && probe.left.devid[1] == 0x13u && probe.left.devid[2] == 0x10u);
    assert(probe.right.devid[0] == 0x43u && probe.right.devid[1] == 0x13u && probe.right.devid[2] == 0x10u);

    v1_dac_reg_op_t ops[12];
    size_t nops = v1_dac_build_init_sequence(V1_DAC_FILT_NOS, 0x30u, ops, 12);
    assert(nops == 9);
    assert(v1_dac_init_dual_i2c(V1_DAC_FILT_NOS, 0x30u, 0) == 0);

    /* 3. Multitool UI: Wi-Fi scan and HW probe screens */
    assert(gfx_open_memory(240, 320) == 0);
    tools_open();
    assert(strcmp(tools_screen_name(), "tools") == 0);
    tools_draw();

    /* Open Wi-Fi, start scan, results arrive after the scan delay, exit back */
    assert(tools_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(tools_screen_name(), "tools:wifi") == 0);
    assert(tools_tick(500) == 0);
    assert(tools_tick(10000) == 1);
    tools_draw();
    assert(tools_action(ACT_BACK) == 0);
    assert(strcmp(tools_screen_name(), "tools") == 0);

    /* Open HW probe, then exit back */
    assert(tools_action(ACT_NEXT) == 0);
    assert(tools_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(tools_screen_name(), "tools:hw") == 0);
    tools_draw();
    assert(tools_action(ACT_BACK) == 0);
    assert(tools_action(ACT_PREV) == 0);

    /* Back from menu returns 1 (exit to Home) */
    assert(tools_action(ACT_BACK) == 1);
    gfx_close();

    printf("PASS v1_display + v1_dac + tools_ui (all checks OK)\n");
    return 0;
}
