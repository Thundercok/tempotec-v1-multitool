/* Host unit test for v1_display.c, v1_dac.c, and wifi_ui.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gfx.h"
#include "wifi_ui.h"
#include "ui_parts_stub.h"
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

    /* 2b. UAC2 Asynchronous USB DAC suite (44.1kHz..384kHz + CS43131 HW passthrough vol) */
    size_t nrates = 0;
    const uint32_t *rates = v1_uac2_supported_rates(&nrates);
    assert(nrates == V1_UAC2_NUM_RATES && rates[0] == 44100u && rates[7] == 384000u);
    assert(v1_uac2_rate_valid(44100u) == 1);
    assert(v1_uac2_rate_valid(384000u) == 1);
    assert(v1_uac2_rate_valid(40000u) == 0);
    assert(v1_uac2_next_sample_rate(384000u, 1) == 44100u);
    assert(v1_uac2_next_sample_rate(44100u, -1) == 384000u);
    assert(v1_uac2_calc_async_feedback(44100u) == 361267u);
    assert(v1_uac2_calc_async_feedback(48000u) == 393216u);
    assert(v1_uac2_calc_async_feedback(384000u) == 3145728u);
    assert(v1_uac2_volume_db_x10(0u) == 0);
    assert(v1_uac2_volume_db_x10(48u) == -240);
    assert(v1_uac2_volume_db_x10(192u) == -960);
    assert(v1_uac2_volume_db_x10(250u) == -960);

    v1_uac2_state_t uac2;
    v1_uac2_init(&uac2);
    assert(uac2.mode == V1_UAC2_OFF);
    assert(uac2.sample_rate_hz == 44100u);
    assert(uac2.hw_vol_steps == 48u);
    assert(uac2.passthrough_vol == 1);

    assert(v1_uac2_set_mode(&uac2, 1, 0) == 0);
    assert(uac2.mode == V1_UAC2_STREAMING);
    assert(uac2.simulated == 1 && uac2.hw_i2c_applied == 0 && uac2.gadget_bound == 0);
    assert(uac2.host_connected == 0);
    assert(probe.simulated == 1 && probe.bus_ok == 1);
    assert(v1_uac2_set_sample_rate(&uac2, 384000u, 0) == 0);
    assert(uac2.sample_rate_hz == 384000u && uac2.last_clk_reg == 0x33u && uac2.last_sig_reg == 0x0Cu);
    assert(v1_uac2_set_sample_rate(&uac2, 40000u, 0) == -1);
    assert(v1_uac2_set_hw_volume(&uac2, 24u, 0) == 0);
    assert(uac2.hw_vol_steps == 24u && v1_uac2_volume_db_x10(uac2.hw_vol_steps) == -120);
    assert(v1_uac2_set_hw_volume(&uac2, 192u, 0) == 0);
    assert(uac2.mode == V1_UAC2_MUTED);
    assert(v1_uac2_set_hw_volume(&uac2, 36u, 0) == 0);
    assert(uac2.mode == V1_UAC2_STREAMING);
    assert(v1_uac2_set_filter(&uac2, V1_DAC_FILT_NOS, 0) == 0 && uac2.last_filt_reg == 0x0Eu);
    assert(v1_uac2_set_gain(&uac2, 1, 0) == 0 && uac2.gain_high == 1 && uac2.last_hp_ctl_reg == 0x02u);

    v1_dac_reg_op_t vol_ops[2];
    assert(v1_uac2_build_volume_ops(36u, vol_ops) == 2u);
    assert(vol_ops[0].reg == CS43131_REG_PCM_VOL_A && vol_ops[0].val == 36u);
    assert(vol_ops[1].reg == CS43131_REG_PCM_VOL_B && vol_ops[1].val == 36u);

    v1_uac2_tick(&uac2, 25u);
    assert(uac2.packet_count == 200u);
    assert(v1_uac2_set_mode(&uac2, 0, 0) == 0 && uac2.mode == V1_UAC2_OFF);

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

    /* PLAY_HOLD opens AP detail; NEXT cycles APs; BACK returns to list. */
    assert(wifi_action(ACT_PLAY_HOLD) == 0);
    assert(strcmp(wifi_screen_name(), "wifi:detail") == 0);
    assert(strcmp(wifi_cursor_name(), "Cafe") == 0);
    wifi_draw();
    assert(wifi_action(ACT_NEXT) == 0);
    assert(strcmp(wifi_cursor_name(), "Home") == 0);
    assert(wifi_action(ACT_BACK) == 0);
    assert(strcmp(wifi_screen_name(), "wifi") == 0);

    /* Multi-BSSID (second Home) and hidden SSID stay visible; PLAY on hidden opens detail. */
    wifi_test_add_ap("Home", "[WPA2-PSK-CCMP][WPS][ESS]", -55);
    wifi_test_add_ap("", "[WPA2-PSK-CCMP][ESS]", -80);
    assert(wifi_action(ACT_NEXT) == 0);               /* Cafe */
    assert(wifi_action(ACT_NEXT) == 0);               /* Home (2nd BSSID) */
    assert(strcmp(wifi_cursor_name(), "Home") == 0);
    assert(wifi_action(ACT_NEXT) == 0);               /* <hidden> */
    assert(strcmp(wifi_cursor_name(), "<hidden>") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi:detail") == 0);
    wifi_draw();
    assert(wifi_action(ACT_BACK) == 0);

    /* Scan again: a scan finishes after the delay */
    assert(wifi_action(ACT_NEXT) == 0);
    assert(strcmp(wifi_cursor_name(), "Scan again") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(wifi_tick(500) == 0);
    assert(wifi_tick(5000) == 1);

    /* BACK from the list leaves the Wi-Fi screens for Settings */
    assert(wifi_action(ACT_BACK) == 1);

    /* SD-card wifi.txt: auto-join on open + instant join from list */
    const char *creds = "/tmp/test_v1_wifi_creds.txt";
    FILE *cf = fopen(creds, "w");
    assert(cf != NULL);
    fprintf(cf, "# home wifi\nHome=supersecret\n");
    fclose(cf);
    wifi_set_creds_path(creds);
    wifi_open();
    wifi_test_add_ap("Other", "WPA2", -35);
    wifi_test_add_ap("Home", "WPA2", -45);
    /* Scan starts at 10000 ms, finishes at 15000 ms -> auto-join picks Home. */
    assert(wifi_tick(10000) == 0);
    assert(wifi_tick(15000) == 1);
    assert(strcmp(wifi_cursor_name(), "Home") == 0);
    assert(strcmp(wifi_screen_name(), "wifi") == 0); /* host join_start returns -1 */
    /* Instant join from list: Home skips WS_PASS; Other opens WS_PASS. */
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi") == 0);
    assert(wifi_action(ACT_PREV) == 0);
    assert(strcmp(wifi_cursor_name(), "Other") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi:pass") == 0);
    assert(wifi_action(ACT_BACK) == 0);
    assert(wifi_action(ACT_BACK) == 1);
    remove(creds);
    wifi_set_creds_path(NULL);

    /* /usr/data/player/wifi.txt takes priority over SD-card wifi.txt,
     * falls back to SD card, and saves credentials on successful join. */
    const char *user_creds = "/tmp/test_v1_user_wifi_creds.txt";
    const char *sd_creds = "/tmp/test_v1_sd_wifi_creds.txt";
    FILE *uf = fopen(user_creds, "w");
    assert(uf != NULL);
    fprintf(uf, "# saved networks\nHome=from_user\n");
    fclose(uf);
    FILE *sf = fopen(sd_creds, "w");
    assert(sf != NULL);
    fprintf(sf, "Home=from_sd\nCafe=cafepass1\n");
    fclose(sf);

    wifi_set_user_creds_path(user_creds);
    wifi_set_creds_path(sd_creds);
    wifi_test_set_join_ok(1);

    /* Open Cafe via manual password entry ("aaaaaaaa") -> join succeeds -> saved to user_creds */
    wifi_open();
    wifi_test_add_ap("OtherNet", "WPA2", -35);
    assert(wifi_tick(20000) == 0);
    assert(wifi_tick(25000) == 1);
    assert(strcmp(wifi_cursor_name(), "OtherNet") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi:pass") == 0);
    for (int i = 0; i < 8; i++)
        assert(wifi_action(ACT_PLAYPAUSE) == 0); /* 'a' x 8 */
    assert(wifi_action(ACT_PREV) == 0);         /* wrap to OK */
    assert(wifi_action(ACT_PLAYPAUSE) == 0);    /* OK -> starts join */
    assert(strcmp(wifi_screen_name(), "wifi:connect") == 0);
    assert(wifi_tick(30000) == 1);              /* link up -> join_finish(1) */
    assert(strcmp(wifi_screen_name(), "wifi") == 0);
    char label[64];
    wifi_link_label(label, sizeof label);
    assert(strcmp(label, "OtherNet") == 0);

    /* Verify user_creds kept # comment, Home=from_user, and added OtherNet=aaaaaaaa */
    FILE *vf = fopen(user_creds, "r");
    assert(vf != NULL);
    char buf[512];
    size_t n = fread(buf, 1, sizeof buf - 1, vf);
    buf[n] = '\0';
    fclose(vf);
    assert(strstr(buf, "# saved networks\n") != NULL);
    assert(strstr(buf, "Home=from_user\n") != NULL);
    assert(strstr(buf, "OtherNet=aaaaaaaa\n") != NULL);
    {
        struct stat st;
        assert(stat(user_creds, &st) == 0);
        assert((st.st_mode & 0777) == 0600);
    }

    /* Verify SD-card fallback still works when SSID is only in sd_creds */
    wifi_test_set_join_ok(0);
    wifi_open();
    wifi_test_add_ap("Cafe", "WPA2", -40);
    assert(wifi_tick(35000) == 0);
    assert(wifi_tick(40000) == 1);
    assert(strcmp(wifi_cursor_name(), "Cafe") == 0);
    assert(wifi_action(ACT_PLAYPAUSE) == 0);
    assert(strcmp(wifi_screen_name(), "wifi") == 0); /* Cafe matched sd_creds, skipped WS_PASS */

    /* Background startup auto-join connects without opening Wi-Fi Settings */
    FILE *bf = fopen(user_creds, "w");
    assert(bf != NULL);
    fprintf(bf, "BgNet=bgsecret1\n");
    fclose(bf);
    wifi_test_set_join_ok(1);
    wifi_init();
    assert(wifi_bg_active() == 1);
    wifi_test_add_ap("BgNet", "WPA2", -38);
    assert(wifi_tick(45000) == 0);
    assert(wifi_tick(50000) == 1); /* scan finishes -> auto-join starts in bg */
    assert(strcmp(wifi_screen_name(), "wifi") == 0);
    assert(wifi_bg_active() == 1);
    assert(wifi_tick(55000) == 1); /* link up -> join_finish(1) */
    assert(wifi_bg_active() == 0);
    wifi_link_label(label, sizeof label);
    assert(strcmp(label, "BgNet") == 0);

    remove(user_creds);
    remove(sd_creds);
    wifi_set_user_creds_path(NULL);
    wifi_set_creds_path(NULL);

    /* 4. Wi-Fi 2.4 GHz Channel Congestion Radar & BSSID CSV Logger */
    wifi_test_clear_aps();
    wifi_open_radar();
    assert(strcmp(wifi_screen_name(), "wifi:radar") == 0);
    wifi_test_add_ap_ex("Corp-6A", "aa:bb:cc:00:00:01", 2437, "WPA2", -42, "[WPA2-PSK-CCMP]");
    wifi_test_add_ap_ex("Corp-6B", "aa:bb:cc:00:00:02", 2437, "WPA3", -48, "[WPA2-SAE-CCMP]");
    wifi_test_add_ap_ex("Overlap-5", "aa:bb:cc:00:00:03", 2432, "WPA2", -52, "[WPA2-PSK-CCMP]");
    wifi_test_add_ap_ex("=CMD|'calc'!A0", "aa:bb:cc:00:00:04", 2412, "OPEN", -58, "[ESS]");
    wifi_test_add_ap_ex("Studio-5G", "aa:bb:cc:00:00:05", 5180, "WPA3", -45, "[WPA2-SAE-CCMP]");

    wifi_radar_stats_t rstat;
    wifi_compute_radar(&rstat);
    assert(rstat.n_total == 5);
    assert(rstat.n_24g == 4 && rstat.n_5g == 1);
    assert(rstat.n_open == 1 && rstat.n_wpa2 == 2 && rstat.n_wpa3 == 2);
    assert(rstat.ch_count[6] == 2 && rstat.ch_count[5] == 1 && rstat.ch_count[1] == 1);
    assert(rstat.ch_score[6] > rstat.ch_score[1]);
    assert(rstat.ch_score[1] > rstat.ch_score[11]);
    assert(rstat.best_ch == 11);

    wifi_draw();
    assert(wifi_action(ACT_NEXT) == 0);
    assert(wifi_selected_channel() == 1);
    assert(strcmp(wifi_cursor_name(), "CH 1") == 0);
    wifi_draw();

    const char *csv_path = "/tmp/test_v1_wifi_bssids.csv";
    remove(csv_path);
    wifi_set_csv_path(csv_path);
    int rows = wifi_export_bssid_csv(NULL, 1700000000L);
    assert(rows == 5);
    assert(wifi_csv_exports() >= 1);

    FILE *csvf = fopen(csv_path, "r");
    assert(csvf != NULL);
    char csvbuf[2048];
    size_t csvn = fread(csvbuf, 1, sizeof csvbuf - 1, csvf);
    csvbuf[csvn] = '\0';
    fclose(csvf);
    assert(strstr(csvbuf, "timestamp,bssid,ssid,channel,freq_mhz,rssi_dbm,security,flags\n") != NULL);
    assert(strstr(csvbuf, "\"'=CMD|'calc'!A0\"") != NULL);
    assert(strstr(csvbuf, "\"Studio-5G\",36,5180,-45,\"WPA3\"") != NULL);
    remove(csv_path);
    wifi_set_csv_path(NULL);

    /* 5. Passive Rogue-AP Watchlist: Evil-Twin, OPEN AP, and RSSI Spike */
    wifi_clear_baseline();
    wifi_test_clear_aps();
    wifi_test_add_ap_ex("Office-Mesh", "aa:bb:cc:01:02:03", 2437, "WPA2", -58, "[WPA2-PSK-CCMP]");
    wifi_test_add_ap_ex("Guest-Open", "11:22:33:44:55:66", 2412, "OPEN", -64, "[ESS]");
    wifi_record_scan_baseline();

    /* Next scan: Evil-Twin OPEN clone of Office-Mesh + +18 dBm spike on Guest-Open */
    wifi_test_clear_aps();
    wifi_test_add_ap_ex("Office-Mesh", "aa:bb:cc:01:02:03", 2437, "WPA2", -56, "[WPA2-PSK-CCMP]");
    wifi_test_add_ap_ex("Office-Mesh", "de:ad:be:ef:00:01", 2437, "OPEN", -40, "[ESS]");
    wifi_test_add_ap_ex("Guest-Open", "11:22:33:44:55:66", 2412, "OPEN", -46, "[ESS]");

    wifi_alert_t wal[WIFI_MAX_ALERTS];
    int wn = wifi_compute_watchlist(wal, WIFI_MAX_ALERTS);
    int saw_twin = 0, saw_spike = 0, saw_open = 0;
    for (int i = 0; i < wn; i++) {
        if (wal[i].type == WIFI_ALERT_EVIL_TWIN && strcmp(wal[i].ssid, "Office-Mesh") == 0)
            saw_twin = 1;
        if (wal[i].type == WIFI_ALERT_RSSI_SPIKE && strcmp(wal[i].ssid, "Guest-Open") == 0 && wal[i].delta_db == 18)
            saw_spike = 1;
        if (wal[i].type == WIFI_ALERT_OPEN && strcmp(wal[i].ssid, "Guest-Open") == 0)
            saw_open = 1;
    }
    assert(saw_twin == 1);
    assert(saw_spike == 1);
    assert(saw_open == 1);
    wifi_draw();
    assert(wifi_action(ACT_BACK) == 1);

    gfx_close();

    printf("PASS v1_display + v1_dac + wifi_ui (all checks OK)\n");
    return 0;
}
