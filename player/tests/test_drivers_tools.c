/* Host unit test for v1_display.c, v1_dac.c, and wifi_ui.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "wifi_ui.h"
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

    /* 3. Wi-Fi screens under Settings (host: no radio, list injected) */
    assert(gfx_open_memory(240, 320) == 0);
    char lbl[32];
    wifi_link_label(lbl, sizeof lbl);
    assert(strcmp(lbl, "Off") == 0);

    wifi_open();
    assert(strcmp(wifi_screen_name(), "wifi") == 0);
    wifi_test_add_ap("Home", "WPA2", -40);
    wifi_test_add_ap("Cafe", "OPEN", -70);
    wifi_draw();

    /* Rows: Home, Cafe, Scan again. Home is WPA2: PLAY opens the password entry. */
    assert(strcmp(wifi_cursor_name(), "Home") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi:pass") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);          /* adds "a" */
    wifi_draw();
    assert(wifi_action(ACT_PREV) == 0);               /* wraps to OK: too short */
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi:pass") == 0);
    assert(wifi_action(ACT_BACK) == 0);
    assert(strcmp(wifi_screen_name(), "wifi") == 0);

    /* Cafe is open: PLAY tries to join; host has no radio, so it stays on the list. */
    assert(wifi_action(ACT_NEXT) == 0);
    assert(strcmp(wifi_cursor_name(), "Cafe") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi") == 0);
    wifi_draw();

    /* Scan again: a scan finishes after the delay */
    assert(wifi_action(ACT_NEXT) == 0);
    assert(strcmp(wifi_cursor_name(), "Scan again") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(wifi_tick(500) == 0);
    assert(wifi_tick(5000) == 1);

    /* BACK from the list leaves the Wi-Fi screens for Settings */
    assert(wifi_action(ACT_BACK) == 1);
    gfx_close();

    printf("PASS v1_display + v1_dac + wifi_ui (all checks OK)\n");
    return 0;
}
