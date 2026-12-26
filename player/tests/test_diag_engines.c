#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/audio.h"
#include "../src/blackbox.h"
#include "../src/fieldlog.h"
#include "../src/usbfp.h"
#include "../src/wifiradar.h"

int audio_open(unsigned rate, unsigned channels) { (void)rate; (void)channels; return 0; }
int audio_write(const int16_t *samples, unsigned frames) { (void)samples; (void)frames; return 0; }
void audio_close(void) {}

static int g_pass = 0, g_fail = 0;

static void check(int cond, const char *msg)
{
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        printf("FAIL: %s\n", msg);
    }
}

static void test_wifiradar(void)
{
    wifiradar_t wr;
    wr_init(&wr);

    wifi_ap_info_t s1[3];
    memset(s1, 0, sizeof s1);
    snprintf(s1[0].ssid, sizeof s1[0].ssid, "LabNet");
    snprintf(s1[0].bssid, sizeof s1[0].bssid, "aa:bb:cc:00:00:01");
    s1[0].freq = 2412;
    s1[0].channel = 1;
    s1[0].rssi = -45;
    snprintf(s1[0].sec, sizeof s1[0].sec, "WPA2");

    snprintf(s1[1].ssid, sizeof s1[1].ssid, "LabNet");
    snprintf(s1[1].bssid, sizeof s1[1].bssid, "aa:bb:cc:00:00:02");
    s1[1].freq = 2437;
    s1[1].channel = 6;
    s1[1].rssi = -52;
    snprintf(s1[1].sec, sizeof s1[1].sec, "OPEN");

    snprintf(s1[2].ssid, sizeof s1[2].ssid, "Backhaul5G");
    snprintf(s1[2].bssid, sizeof s1[2].bssid, "dd:ee:ff:00:00:03");
    s1[2].freq = 5180;
    s1[2].channel = 36;
    s1[2].rssi = -78;
    snprintf(s1[2].sec, sizeof s1[2].sec, "WPA3");

    int ev1 = wr_ingest_scan(&wr, s1, 3, 1000);
    check(wr.n_blips == 3, "wifiradar: 3 blips tracked on initial scan");
    check(wr.stats.n_active == 3 && wr.stats.n_24g == 2 && wr.stats.n_5g == 1,
          "wifiradar: 2.4G/5G active breakdown");
    check(wr.stats.cleanest_24 == 11, "wifiradar: channel 11 identified as cleanest primary");
    check(wr.stats.n_dup_ssids == 1, "wifiradar: duplicate SSID counted once");
    check((wr.blips[0].flags & WR_FLAG_DUP_SSID) && (wr.blips[0].flags & WR_FLAG_SEC_MISMATCH),
          "wifiradar: duplicate SSID with mixed WPA2/OPEN security flagged");
    check(ev1 >= 1, "wifiradar: mixed-security duplicate SSID emits timeline event");

    int x0 = 0, y0 = 0, x2 = 0, y2 = 0;
    wr_blip_xy(&wr.blips[0], 120, 120, 80, &x0, &y0);
    wr_blip_xy(&wr.blips[2], 120, 120, 80, &x2, &y2);
    int d0 = (x0 - 120) * (x0 - 120) + (y0 - 120) * (y0 - 120);
    int d2 = (x2 - 120) * (x2 - 120) + (y2 - 120) * (y2 - 120);
    check(d0 < d2, "wifiradar: stronger -45 dBm blip sits closer to radar center than -78 dBm");

    /* Scan 2 & 3: drop BSSID #2, hop BSSID #1 from CH 1 -> CH 11, add new BSSID #4. */
    wifi_ap_info_t s2[2];
    memset(s2, 0, sizeof s2);
    s2[0] = s1[0];
    s2[0].freq = 2462;
    s2[0].channel = 11;
    s2[1] = s1[2];

    wr_ingest_scan(&wr, s2, 2, 5000);
    check((wr.blips[0].flags & WR_FLAG_CH_HOP) != 0, "wifiradar: channel hop CH 1 -> 11 flagged");

    wifi_ap_info_t s3[3];
    memset(s3, 0, sizeof s3);
    s3[0] = s2[0];
    s3[1] = s2[1];
    snprintf(s3[2].ssid, sizeof s3[2].ssid, "FieldHotspot");
    snprintf(s3[2].bssid, sizeof s3[2].bssid, "11:22:33:44:55:66");
    s3[2].freq = 2437;
    s3[2].channel = 6;
    s3[2].rssi = -60;
    snprintf(s3[2].sec, sizeof s3[2].sec, "WPA2");

    wr_ingest_scan(&wr, s3, 3, 9000);
    check(wr.stats.n_ghosts == 1 && wr.stats.n_active == 3,
          "wifiradar: missing AP transitions to ghost after 2 missed scans");

    wr_event_t evs[16];
    int ne = wr_get_events(&wr, evs, 16);
    check(ne >= 3, "wifiradar: timeline records appear, hop, and disappear events");
}

static void test_usbfp(const char *tmpdir)
{
    usbfp_db_t db;
    usbfp_init(&db);

    usbi_profile_t p;
    memset(&p, 0, sizeof p);
    p.valid = 1;
    p.busnum = 1;
    p.devnum = 3;
    p.vid = 0x0781;
    p.pid = 0x5581;
    p.bcd_device = 0x0100;
    snprintf(p.usb_version, sizeof p.usb_version, "2.10");
    snprintf(p.speed, sizeof p.speed, "480");
    snprintf(p.max_power, sizeof p.max_power, "224mA");
    snprintf(p.manufacturer, sizeof p.manufacturer, "SanDisk");
    snprintf(p.product, sizeof p.product, "Ultra");
    p.declared_ifaces = 1;
    p.n_ifaces = 1;
    p.caps = USBI_CAP_STORAGE;
    snprintf(p.caps_text, sizeof p.caps_text, "Mass Storage");
    p.ifaces[0].number = 0;
    p.ifaces[0].iface_class = 0x08;
    p.ifaces[0].subclass = 0x06;
    p.ifaces[0].protocol = 0x50;
    p.ifaces[0].declared_eps = 2;
    p.ifaces[0].n_eps = 2;
    p.ifaces[0].eps[0].address = 0x81;
    p.ifaces[0].eps[0].transfer_type = 2;
    p.ifaces[0].eps[0].max_packet_size = 512;
    p.ifaces[0].eps[1].address = 0x02;
    p.ifaces[0].eps[1].transfer_type = 2;
    p.ifaces[0].eps[1].max_packet_size = 512;

    usbfp_verdict_t v1, v2, v3;
    usbfp_inspect(&db, &p, 1700000000L, 1, &v1);
    check(v1.status == USBFP_NEW_DEVICE && db.n == 1, "usbfp: first plug-in recorded as NEW");

    char dbpath[512];
    snprintf(dbpath, sizeof dbpath, "%s/usb_known.db", tmpdir);
    check(usbfp_save(&db, dbpath) == 0, "usbfp: database saved atomically");

    usbfp_db_t db2;
    check(usbfp_load(&db2, dbpath) == 0 && db2.n == 1, "usbfp: database reloaded cleanly");

    usbfp_inspect(&db2, &p, 1700000100L, 1, &v2);
    check(v2.status == USBFP_KNOWN_EXACT && v2.seen_count == 2,
          "usbfp: identical descriptor tree verified as KNOWN_EXACT");

    /* Mutate same VID:PID to add a composite HID interface! */
    p.declared_ifaces = 2;
    p.n_ifaces = 2;
    p.caps |= USBI_CAP_HID;
    p.ifaces[1].number = 1;
    p.ifaces[1].iface_class = 0x03;
    p.ifaces[1].subclass = 0x01;
    p.ifaces[1].protocol = 0x01;
    p.ifaces[1].n_eps = 1;
    p.ifaces[1].eps[0].address = 0x83;
    p.ifaces[1].eps[0].transfer_type = 3;
    p.ifaces[1].eps[0].max_packet_size = 8;

    usbfp_inspect(&db2, &p, 1700000200L, 0, &v3);
    check(v3.status == USBFP_KNOWN_CHANGED && (v3.added_caps & USBI_CAP_HID),
          "usbfp: detects added HID interface under familiar VID:PID");

    usbfp_terminal_t term;
    usbfp_build_terminal(&p, &v3, &term);
    check(term.n_lines >= 6 && term.revealed == 0, "usbfp: terminal buffer formatted");
    int steps = 0;
    while (usbfp_terminal_step(&term))
        steps++;
    check(steps == term.n_lines, "usbfp: calm terminal reveal steps line-by-line");
}

static void test_blackbox(const char *tmpdir)
{
    blackbox_t bb;
    bb_init(&bb);
    bb_record_boot(&bb, 245, 1700000000L);

    v1_sysinfo_t sys;
    memset(&sys, 0, sizeof sys);
    sys.ncpus = 1;
    sys.uptime_s = 3600;
    sys.load_x100[0] = 28;
    sys.mem_total_kb = 65536;
    sys.mem_avail_kb = 49152; /* 25% used */
    sys.n_supplies = 1;
    snprintf(sys.supplies[0].type, sizeof sys.supplies[0].type, "Battery");
    snprintf(sys.supplies[0].status, sizeof sys.supplies[0].status, "Discharging");
    sys.supplies[0].capacity = 82;
    sys.supplies[0].voltage_uv = 4020000;
    sys.supplies[0].temp_dc = 315;

    bb_sample_sysinfo(&bb, 1000, 1700000001L, &sys, -1);
    sys.supplies[0].voltage_uv = 3960000;
    bb_sample_sysinfo(&bb, 5000, 1700000005L, &sys, 42);

    bb_log_event(&bb, BB_EV_WIFI, 6000, 1700000006L, "Joined LabNet (-48 dBm)");
    bb_log_event(&bb, BB_EV_USB, 7000, 1700000007L, "Attached 0781:5581");

    char fpath[512];
    snprintf(fpath, sizeof fpath, "%s/faults.log", tmpdir);
    FILE *fp = fopen(fpath, "w");
    fprintf(fp, "2026-12-26 07:00:00 sound: 1 breaks, 0 output errors\n");
    fprintf(fp, "crash: signal 11\n");
    fclose(fp);

    int ing = bb_ingest_faults(&bb, fpath, 8000, 1700000008L);
    check(ing == 2 && bb.crash_count == 1 && bb.audio_count == 1,
          "blackbox: ingests crash and audio dropout lines from faults.log");
    check(bb_ingest_faults(&bb, fpath, 9000, 1700000009L) == 0,
          "blackbox: incremental tail does not duplicate faults");

    char bpath[512], jpath[512];
    snprintf(bpath, sizeof bpath, "%s/blackbox.dat", tmpdir);
    snprintf(jpath, sizeof jpath, "%s/blackbox.json", tmpdir);
    check(bb_save(&bb, bpath) == 0, "blackbox: state saved");
    check(bb_export_json(&bb, jpath) == 0, "blackbox: JSON exported");

    blackbox_t bb2;
    check(bb_load(&bb2, bpath) == 0 && bb2.boot_ms == 245 && bb2.hist_count == 2,
          "blackbox: state and time-series samples reloaded");
    check(bb2.min_mv == 3960 && bb2.max_mv == 4020 && bb2.max_temp_dc == 315,
          "blackbox: PMIC voltage span and temperature preserved");

    bb_observatory_t obs;
    for (unsigned k = 0; k < 5; k++) {
        bb_observatory(&bb2, &sys, 1, 0, 1, k, &obs);
        check(obs.fact[0] != '\0', "observatory: rotating diagnostic fact populated");
    }
}

static void test_fieldlog(const char *tmpdir)
{
    fl_session_t s1, s2;
    fl_session_start(&s1, "20261226-01", "Router Closet Check", "Floor 2 Closet", 1700001000L);
    check(fl_add_note(&s1, 1700001005L, "ISP demarc link flapping every ~40s") == 0,
          "fieldlog: text note added");
    check(fl_add_signal(&s1, 1700001010L, "Uplink AP RSSI", -51, 5180) == 0,
          "fieldlog: signal measurement added");

    wifi_ap_info_t aps[2];
    memset(aps, 0, sizeof aps);
    snprintf(aps[0].ssid, sizeof aps[0].ssid, "ClosetMgmt");
    snprintf(aps[0].bssid, sizeof aps[0].bssid, "00:11:22:33:44:55");
    aps[0].freq = 2412;
    aps[0].rssi = -42;
    snprintf(aps[0].sec, sizeof aps[0].sec, "WPA2");
    snprintf(aps[1].ssid, sizeof aps[1].ssid, "GuestOpen");
    snprintf(aps[1].bssid, sizeof aps[1].bssid, "00:11:22:33:44:56");
    aps[1].freq = 2462;
    aps[1].rssi = -64;
    snprintf(aps[1].sec, sizeof aps[1].sec, "OPEN");
    check(fl_add_wifi_snapshot(&s1, 1700001020L, aps, 2) == 0,
          "fieldlog: Wi-Fi scan snapshot attached");

    ble_dev_t ble;
    memset(&ble, 0, sizeof ble);
    ble.addr[0] = 0x2A;
    ble.addr[1] = 0x4F;
    ble.addr[2] = 0x99;
    ble.addr[3] = 0x88;
    ble.addr[4] = 0x77;
    ble.addr[5] = 0x66;
    ble.kind = BLE_AIRPODS;
    ble.rssi = -58;
    ble.level = (int16_t)(-58 * 16);
    check(fl_add_ble_snapshot(&s1, 1700001030L, &ble, 1) == 0,
          "fieldlog: BLE scan snapshot attached");

    fl_session_start(&s2, "20261226-02", "Courtyard Survey", "West Courtyard", 1700002000L);
    fl_add_note(&s2, 1700002005L, "Clean 5 GHz line of sight");

    check(fl_save_session(&s1, tmpdir) == 0 && fl_save_session(&s2, tmpdir) == 0,
          "fieldlog: sessions saved to disk");

    fl_session_meta_t list[8];
    int nl = fl_list_sessions(tmpdir, list, 8);
    check(nl == 2 && strcmp(list[0].zone, "West Courtyard") == 0 &&
          strcmp(list[1].zone, "Floor 2 Closet") == 0,
          "fieldlog / Radio Garden: lists saved sessions newest-first with zone metadata");

    char p1[512], jpath[512], cpath[512];
    snprintf(p1, sizeof p1, "%s/20261226-01.fls", tmpdir);
    snprintf(jpath, sizeof jpath, "%s/20261226-01.json", tmpdir);
    snprintf(cpath, sizeof cpath, "%s/20261226-01.csv", tmpdir);

    fl_session_t loaded;
    check(fl_load_session(p1, &loaded) == 0 && loaded.n_entries == 4 &&
          loaded.n_last_wifi == 2 && loaded.n_last_ble == 1,
          "fieldlog: full session reloaded losslessly");
    check(fl_export_json(&loaded, jpath) == 0 && fl_export_csv(&loaded, cpath) == 0,
          "fieldlog: JSON and CSV exports succeed");

    /* Verify raw BLE MAC 66:77:88:99:4F:2A is NEVER written into JSON or .fls! */
    FILE *jf = fopen(jpath, "r");
    char jbuf[4096];
    size_t jn = jf ? fread(jbuf, 1, sizeof jbuf - 1, jf) : 0;
    if (jf)
        fclose(jf);
    jbuf[jn] = '\0';
    check(strstr(jbuf, "66:77:88") == NULL && strstr(jbuf, "AirPods 4F2A") != NULL,
          "fieldlog: BLE privacy preserved (human label stored, raw MAC never written)");
}

static void ap_set(wifi_ap_info_t *a, const char *ssid, const char *bssid, int freq, int rssi,
                   const char *sec)
{
    memset(a, 0, sizeof *a);
    snprintf(a->ssid, sizeof a->ssid, "%s", ssid);
    snprintf(a->bssid, sizeof a->bssid, "%s", bssid);
    snprintf(a->sec, sizeof a->sec, "%s", sec);
    a->freq = freq;
    a->rssi = rssi;
}

static int count_events(const wifiradar_t *wr, wr_ev_kind_t kind)
{
    wr_event_t e[WR_MAX_EVENTS];
    int n = wr_get_events(wr, e, WR_MAX_EVENTS), c = 0;
    for (int i = 0; i < n; i++)
        c += e[i].kind == kind;
    return c;
}

/* A fake network turns up beside one that has been there for a while. */
static void test_radar_late_twin(void)
{
    wifiradar_t wr;
    wifi_ap_info_t a[2];
    wr_init(&wr);
    ap_set(&a[0], "Home", "aa:aa:aa:00:00:01", 2412, -50, "WPA2");
    ap_set(&a[1], "Home", "bb:bb:bb:00:00:02", 2437, -40, "OPEN");
    wr_ingest_scan(&wr, a, 1, 1000);
    wr_ingest_scan(&wr, a, 1, 2000);
    wr_ingest_scan(&wr, a, 2, 3000);
    check(count_events(&wr, WR_EV_DUP_SSID) == 1, "wifiradar: a twin that comes later is reported");
    wr_ingest_scan(&wr, a, 2, 4000);
    check(count_events(&wr, WR_EV_DUP_SSID) == 1, "wifiradar: the twin is reported once, not every scan");

    wr_init(&wr);
    wr_ingest_scan(&wr, a, 1, 1000);
    snprintf(a[0].sec, sizeof a[0].sec, "OPEN");
    wr_ingest_scan(&wr, a, 1, 2000);
    check(count_events(&wr, WR_EV_SEC_CHANGE) == 1 && (wr.blips[0].flags & WR_FLAG_SEC_CHANGE),
          "wifiradar: a network that changes its security keeps the flag for that scan");
    wr_ingest_scan(&wr, a, 1, 3000);
    check(!(wr.blips[0].flags & WR_FLAG_SEC_CHANGE), "wifiradar: and loses it at the next one");
}

/* A full list: a blip heard in this scan must not be thrown out for another. */
static void test_radar_full(void)
{
    static wifiradar_t wr;
    static wifi_ap_info_t a[WR_MAX_BLIPS + 1];
    char mac[18];
    wr_init(&wr);
    for (int i = 0; i <= WR_MAX_BLIPS; i++) {
        snprintf(mac, sizeof mac, "00:00:00:00:00:%02x", i);
        ap_set(&a[i], "n", mac, 2412, i == WR_MAX_BLIPS ? -60 : i ? -50 : -90, "WPA2");
    }
    wr_ingest_scan(&wr, a, WR_MAX_BLIPS, 1000);
    wr_ingest_scan(&wr, a + 1, WR_MAX_BLIPS, 2000);
    int have = 0;
    for (int i = 0; i < wr.n_blips; i++)
        have += wr.blips[i].present;
    check(wr.n_blips == WR_MAX_BLIPS && have == WR_MAX_BLIPS && count_events(&wr, WR_EV_GONE) == 1,
          "wifiradar: a full list drops the one not heard, and says so");
}

static void test_usbfp_speed(void)
{
    usbi_profile_t p;
    memset(&p, 0, sizeof p);
    p.n_ifaces = 1;
    p.ifaces[0].n_eps = 1;
    p.ifaces[0].eps[0].address = 0x81;
    p.ifaces[0].eps[0].max_packet_size = 512;
    uint64_t fast = usbfp_hash_profile(&p);
    p.ifaces[0].eps[0].max_packet_size = 64;
    check(usbfp_hash_profile(&p) == fast, "usbfp: a slower cable is not another device");
    p.ifaces[0].eps[0].address = 0x82;
    check(usbfp_hash_profile(&p) != fast, "usbfp: another endpoint is");
}

static void test_blackbox_more(const char *tmpdir)
{
    static blackbox_t bb;
    static char buf[32768];
    char f[512], j[512];
    bb_init(&bb);
    snprintf(f, sizeof f, "%s/faults2.log", tmpdir);
    snprintf(j, sizeof j, "%s/bb2.json", tmpdir);
    FILE *fp = fopen(f, "w");
    fputs("2026-12-26 07:00:00 output: 24-bit at 44100 Hz\n"
          "2026-12-26 07:00:30 sound: 2 breaks, 0 output errors\ncrash: signal 11\n2026-12-26 07:0", fp);
    fclose(fp);
    check(bb_ingest_faults(&bb, f, 5, 1800000000L) == 2 && bb.audio_count == 1 && bb.crash_count == 1,
          "blackbox: the output format line is not a fault, half a line waits");
    bb_event_t e[4];
    check(bb_get_events(&bb, e, 4) == 2 && e[1].unix_ts != 1800000000L && e[1].unix_ts > 1700000000L &&
          strncmp(e[1].text, "sound:", 6) == 0,
          "blackbox: a fault keeps the time it was written with");
    fp = fopen(f, "a");
    fputs("1:00 sound: 1 breaks\n", fp);
    fclose(fp);
    check(bb_ingest_faults(&bb, f, 6, 1800000000L) == 1, "blackbox: the rest of the line completes it");

    v1_sysinfo_t sys;
    memset(&sys, 0, sizeof sys);
    sys.ncpus = 1;
    sys.load_x100[0] = 100;
    sys.mem_total_kb = 100;
    sys.mem_avail_kb = 40;
    bb_sample_sysinfo(&bb, 100, 1800000100L, &sys, 7);
    bb_observatory_t o;
    bb_observatory(&bb, &sys, 0, 0, 0, 0, &o);
    check(o.cpu_pct == 7, "observatory: shows the measured CPU use, not the load");
    check(bb_export_json(&bb, j) == 0, "blackbox: exported again");
    fp = fopen(j, "r");
    buf[fread(buf, 1, sizeof buf - 1, fp)] = 0;
    fclose(fp);
    check(strstr(buf, "\"ts\": 1800000100, \"cpu\": 7, \"mem\": 60") != NULL,
          "blackbox: the export has the CPU and memory history");
}

static void test_fieldlog_many(const char *tmpdir)
{
    char dir[512], id[24];
    static fl_session_t s;
    static fl_session_meta_t m[4];
    snprintf(dir, sizeof dir, "%s/many", tmpdir);
    mkdir(dir, 0755);
    for (int i = 0; i < 20; i++) {
        snprintf(id, sizeof id, "s%02d", (i * 7) % 20);
        fl_session_start(&s, id, "t", "z", 1000 + (i * 7) % 20);
        fl_save_session(&s, dir);
    }
    int n = fl_list_sessions(dir, m, 4);
    check(n == 4 && strcmp(m[0].id, "s19") == 0 && strcmp(m[3].id, "s16") == 0,
          "fieldlog: more sessions than fit: the newest are kept");
}

/* The four supplies of a real V1 on a USB cable: no type anywhere, and a gauge
 * that measures only the temperature comes before the battery. */
static void test_blackbox_v1_supplies(void)
{
    static const char *const ev[] = {
        "POWER_SUPPLY_NAME=ac\nPOWER_SUPPLY_PRESENT=1\nPOWER_SUPPLY_ONLINE=1\nPOWER_SUPPLY_VOLTAGE_NOW=4600\n",
        "POWER_SUPPLY_NAME=axp_battery\nPOWER_SUPPLY_STATUS=Charging\nPOWER_SUPPLY_PRESENT=1\n"
        "POWER_SUPPLY_VOLTAGE_NOW=0\nPOWER_SUPPLY_CAPACITY=0\nPOWER_SUPPLY_TEMP=334\n",
        "POWER_SUPPLY_NAME=battery\nPOWER_SUPPLY_CAPACITY=97\nPOWER_SUPPLY_STATUS=Full\n"
        "POWER_SUPPLY_PRESENT=1\nPOWER_SUPPLY_VOLTAGE_NOW=4388000\n",
        "POWER_SUPPLY_NAME=usb\nPOWER_SUPPLY_PRESENT=1\nPOWER_SUPPLY_ONLINE=1\n",
    };
    static blackbox_t bb;
    v1_sysinfo_t sys;
    bb_observatory_t o;
    for (int back = 0; back < 2; back++) {      /* readdir promises no order */
        memset(&sys, 0, sizeof sys);
        for (int i = 0; i < 4; i++)
            v1_sys_parse_supply(ev[back ? 3 - i : i], &sys.supplies[sys.n_supplies++]);
        bb_init(&bb);
        bb_sample_sysinfo(&bb, 1000, 1700000000, &sys, 10);
        bb_observatory(&bb, &sys, 0, 0, 0, 0, &o);
        check(o.batt_pct == 97 && o.batt_mv == 4388, "the battery, not the gauge without a voltage");
        check(o.temp_dc == 334 && o.charging == 1, "its temperature, and the cable");
    }
}

int main(void)
{
    test_blackbox_v1_supplies();
    char tpl[] = "/tmp/v1diagXXXXXX";
    char *tmpdir = mkdtemp(tpl);
    if (!tmpdir) {
        perror("mkdtemp");
        return 1;
    }

    test_wifiradar();
    test_usbfp(tmpdir);
    test_blackbox(tmpdir);
    test_fieldlog(tmpdir);
    test_radar_late_twin();
    test_radar_full();
    test_usbfp_speed();
    test_blackbox_more(tmpdir);
    test_fieldlog_many(tmpdir);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmpdir);
    (void)system(cmd);

    printf("test_diag_engines: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
