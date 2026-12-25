/* Host unit tests for usb_inspector (UI-independent engine). */
#include "usb_inspector.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); \
        fails++; \
    } \
} while (0)

static int has_note(const usbi_profile_t *p, const char *code)
{
    for (int i = 0; i < p->n_notes; i++) {
        if (strcmp(p->notes[i].code, code) == 0)
            return 1;
    }
    return 0;
}

static void mk_dir(const char *path)
{
    mkdir(path, 0755);
}

static void wr_file(const char *dir, const char *name, const char *content)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "w");
    assert(f != NULL);
    fputs(content, f);
    fclose(f);
}

static void rm_tree_cmd(const char *root)
{
    char cmd[512];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    (void)system(cmd);
}

static void test_helpers(void)
{
    CHECK(strcmp(usbi_class_name(0x03), "HID") == 0, "class 0x03 HID");
    CHECK(strcmp(usbi_class_name(0x08), "Mass Storage") == 0, "class 0x08 Mass Storage");
    CHECK(strcmp(usbi_class_name(0x01), "Audio") == 0, "class 0x01 Audio");
    CHECK(strcmp(usbi_class_name(0x02), "Communications") == 0, "class 0x02 Communications");
    CHECK(strcmp(usbi_class_name(0xe0), "Wireless") == 0, "class 0xe0 Wireless");
    CHECK(strcmp(usbi_class_name(0xff), "Vendor-Specific") == 0, "class 0xff Vendor");
    CHECK(strcmp(usbi_transfer_name(0x00), "Control") == 0, "ep attr 0 Control");
    CHECK(strcmp(usbi_transfer_name(0x01), "Iso") == 0, "ep attr 1 Iso");
    CHECK(strcmp(usbi_transfer_name(0x02), "Bulk") == 0, "ep attr 2 Bulk");
    CHECK(strcmp(usbi_transfer_name(0x03), "Int") == 0, "ep attr 3 Int");
    CHECK((usbi_class_cap(0x02, 0x06) & USBI_CAP_NETWORK) != 0, "CDC ECM maps to network");
    CHECK((usbi_class_cap(0x02, 0x02) & USBI_CAP_COMM) != 0, "CDC ACM maps to comm");
}

static void test_raw_descriptors(void)
{
    static const uint8_t blob[] = {
        /* Device descriptor (18 B) */
        18, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 64,
        0x6d, 0x04, 0x2b, 0xc5, 0x10, 0x12, 1, 2, 3, 1,
        /* Config descriptor (9 B) */
        9, 0x02, 34, 0, 1, 1, 0, 0x80, 50,
        /* Interface 0: HID, subclass 1, proto 2, 1 ep */
        9, 0x04, 0, 0, 1, 0x03, 0x01, 0x02, 0,
        /* Endpoint 0x81 IN, Interrupt, wMaxPacketSize 8, interval 10 */
        7, 0x05, 0x81, 0x03, 0x08, 0x00, 10
    };
    usbi_profile_t p;
    memset(&p, 0, sizeof p);
    CHECK(usbi_parse_raw_descriptors(blob, sizeof blob, &p) == 0, "raw descriptor parse ok");
    CHECK(p.vid == 0x046d && p.pid == 0xc52b, "raw VID/PID parsed");
    CHECK(strcmp(p.usb_version, "2.00") == 0, "raw USB version 2.00");
    CHECK(p.num_configs == 1 && p.declared_ifaces == 1, "raw config/iface counts");
    CHECK(strcmp(p.max_power, "100mA") == 0, "raw bMaxPower 100mA");
    CHECK(p.n_ifaces == 1 && p.ifaces[0].iface_class == 0x03, "raw interface class HID");
    CHECK(p.ifaces[0].n_eps == 1 && p.ifaces[0].eps[0].address == 0x81, "raw ep 0x81");
    CHECK(p.ifaces[0].eps[0].is_in == 1 && p.ifaces[0].eps[0].transfer_type == 3, "raw ep IN Int");
    CHECK(p.ifaces[0].eps[0].max_packet_size == 8, "raw ep mps 8");
    CHECK(usbi_parse_raw_descriptors(NULL, 0, &p) == -1, "raw null rejected");
}

static void create_hid_device(const char *usb_dir, const char *id)
{
    char d[512], ifd[512], epd[512];
    snprintf(d, sizeof d, "%s/%s", usb_dir, id);
    mk_dir(d);
    wr_file(d, "idVendor", "046d\n");
    wr_file(d, "idProduct", "c52b\n");
    wr_file(d, "bcdDevice", "1210\n");
    wr_file(d, "version", " 2.00\n");
    wr_file(d, "speed", "12\n");
    wr_file(d, "manufacturer", "Logitech\n");
    wr_file(d, "product", "USB Receiver\n");
    wr_file(d, "serial", "ABC123\n");
    wr_file(d, "bDeviceClass", "00\n");
    wr_file(d, "bDeviceSubClass", "00\n");
    wr_file(d, "bDeviceProtocol", "00\n");
    wr_file(d, "bNumConfigurations", "1\n");
    wr_file(d, "bConfigurationValue", "1\n");
    wr_file(d, "bNumInterfaces", "1\n");
    wr_file(d, "bMaxPower", "98mA\n");
    wr_file(d, "busnum", "1\n");
    wr_file(d, "devnum", "2\n");

    snprintf(ifd, sizeof ifd, "%s/%s:1.0", usb_dir, id);
    mk_dir(ifd);
    wr_file(ifd, "bInterfaceNumber", "00\n");
    wr_file(ifd, "bAlternateSetting", "00\n");
    wr_file(ifd, "bInterfaceClass", "03\n");
    wr_file(ifd, "bInterfaceSubClass", "01\n");
    wr_file(ifd, "bInterfaceProtocol", "02\n");
    wr_file(ifd, "bNumEndpoints", "01\n");

    snprintf(epd, sizeof epd, "%s/ep_81", ifd);
    mk_dir(epd);
    wr_file(epd, "bEndpointAddress", "81\n");
    wr_file(epd, "bmAttributes", "03\n");
    wr_file(epd, "wMaxPacketSize", "0008\n");
    wr_file(epd, "bInterval", "0a\n");
}

static void test_monitor_lifecycle(void)
{
    char tmpl[] = "/tmp/usbi_test_XXXXXX";
    char *root = mkdtemp(tmpl);
    assert(root != NULL);

    char p1[512], p2[512], p3[512], usb_dir[512];
    snprintf(p1, sizeof p1, "%s/sys", root);
    snprintf(p2, sizeof p2, "%s/sys/bus", root);
    snprintf(p3, sizeof p3, "%s/sys/bus/usb", root);
    snprintf(usb_dir, sizeof usb_dir, "%s/sys/bus/usb/devices", root);
    mk_dir(p1); mk_dir(p2); mk_dir(p3); mk_dir(usb_dir);

    /* Root hub should be ignored. */
    char hub[512];
    snprintf(hub, sizeof hub, "%s/usb1", usb_dir);
    mk_dir(hub);
    wr_file(hub, "idVendor", "1d6b\n");
    wr_file(hub, "idProduct", "0002\n");

    usbi_monitor_t m;
    usbi_init(&m, root);
    CHECK(usbi_poll(&m) == USBI_EVT_NONE, "root hub ignored");
    CHECK(!usbi_has_active(&m), "no active profile initially");

    /* Connect a HID device. */
    create_hid_device(usb_dir, "1-1");
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "connect detected");
    CHECK(usbi_has_active(&m), "active profile set");
    CHECK(m.profile.vid == 0x046d && m.profile.pid == 0xc52b, "sysfs VID/PID");
    CHECK(strcmp(m.profile.manufacturer, "Logitech") == 0, "sysfs manufacturer");
    CHECK(strcmp(m.profile.product, "USB Receiver") == 0, "sysfs product");
    CHECK(strcmp(m.profile.caps_text, "HID") == 0, "classified as HID");
    CHECK(m.profile.n_notes == 0, "clean HID device has 0 notes");
    unsigned g1 = m.gen;

    /* Repeated poll must deduplicate. */
    CHECK(usbi_poll(&m) == USBI_EVT_NONE, "repeated poll deduplicated");
    CHECK(m.gen == g1, "gen unchanged on dedup");

    /* Adding a second device emits connect for the new device. */
    create_hid_device(usb_dir, "1-2");
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "second device detected");
    CHECK(strcmp(m.active_id, "1-2") == 0, "active switched to 1-2");

    /* Removing the active device disconnects and clears profile. */
    char dev2[512];
    snprintf(dev2, sizeof dev2, "%s/1-2", usb_dir);
    rm_tree_cmd(dev2);
    CHECK(usbi_poll(&m) == USBI_EVT_DISCONNECTED, "disconnect detected");
    CHECK(!usbi_has_active(&m), "profile cleared on disconnect");
    CHECK(m.profile.vid == 0 && m.profile.product[0] == '\0', "no stale fields");

    /* Reconnect 1-2 cleanly. */
    create_hid_device(usb_dir, "1-2");
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "reconnect detected");
    CHECK(usbi_poll(&m) == USBI_EVT_NONE, "reconnect does not duplicate");

    usbi_close(&m);
    rm_tree_cmd(root);
}

static void test_anomalies(void)
{
    usbi_profile_t p;
    memset(&p, 0, sizeof p);
    p.valid = 1;
    p.vid = 0;
    p.pid = 0;
    p.num_configs = 0;
    p.dev_class = 0x08; /* contradicts HID interface */
    p.declared_ifaces = 4;
    p.n_ifaces = 4;

    p.ifaces[0].number = 0; p.ifaces[0].iface_class = 0x03; p.ifaces[0].declared_eps = 0; /* HID zero EP */
    p.ifaces[1].number = 1; p.ifaces[1].iface_class = 0x08; p.ifaces[1].declared_eps = 2; p.ifaces[1].n_eps = 2;
    p.ifaces[2].number = 2; p.ifaces[2].iface_class = 0x01; p.ifaces[2].declared_eps = 1; p.ifaces[2].n_eps = 1;
    p.ifaces[3].number = 2; p.ifaces[3].iface_class = 0xff; p.ifaces[3].declared_eps = 1; p.ifaces[3].n_eps = 1; /* dup #2 */

    usbi_classify_profile(&p);
    usbi_analyze_profile(&p);

    CHECK(has_note(&p, "MISSING_ID"), "flags missing VID/PID");
    CHECK(has_note(&p, "NO_STRINGS"), "flags missing strings");
    CHECK(has_note(&p, "NO_CONFIG"), "flags zero configs");
    CHECK(has_note(&p, "DUP_IFACE"), "flags duplicate interface");
    CHECK(has_note(&p, "IFACE_MISMATCH"), "flags iface count mismatch");
    CHECK(has_note(&p, "CLASS_DIFF"), "flags device vs iface class diff");
    CHECK(has_note(&p, "HID_STORAGE"), "flags HID + Mass Storage");
    CHECK(has_note(&p, "MULTI_CLASS"), "flags 3+ unrelated classes");

    /* Ensure neutral wording (never labels a device malicious). */
    for (int i = 0; i < p.n_notes; i++)
        CHECK(strstr(p.notes[i].text, "malicious") == NULL, "neutral anomaly wording");
}

static void test_host_diag(void)
{
    char tmpl[] = "/tmp/usbi_diag_XXXXXX";
    char *root = mkdtemp(tmpl);
    CHECK(root != NULL, "mkdtemp host diag");
    if (!root)
        return;

    char tmpdir[256], path[320];
    snprintf(tmpdir, sizeof tmpdir, "%s/tmp", root);
    mkdir(tmpdir, 0700);
    snprintf(path, sizeof path, "%s/v1_laptop_diag.txt", tmpdir);

    usbi_profile_t p;
    CHECK(usbi_load_host_diag(path, &p) == -1, "missing diag returns -1");

    FILE *f = fopen(path, "w");
    CHECK(f != NULL, "write diag file");
    if (!f)
        return;
    fputs("host=mbp\nos=macOS 26.5\narch=arm64\ncpu=10 cores\n"
          "ram=16 GB\ndisk=120G free\nbattery=15% bat\n"
          "ip=192.168.1.42\nusb=3 dev\nkernel=25.5.0\n", f);
    fclose(f);

    CHECK(usbi_load_host_diag(path, &p) == 0, "load valid diag");
    CHECK(p.valid == 1 && p.is_host_diag == 1, "diag flags set");
    CHECK(strcmp(p.manufacturer, "mbp") == 0, "diag host");
    CHECK(strcmp(p.product, "macOS 26.5") == 0, "diag os");
    CHECK(strcmp(p.serial, "arm64") == 0, "diag arch");
    CHECK(p.n_ifaces == 4, "diag sys rows");
    CHECK(p.n_notes == 2 && p.notes[1].severity == USBI_NOTE_WARN, "diag low battery warn");

    usbi_monitor_t m;
    usbi_init(&m, root);
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "diag auto-connects");
    CHECK(usbi_has_active(&m) && m.profile.is_host_diag, "diag active");
    CHECK(usbi_poll(&m) == USBI_EVT_NONE, "diag unchanged deduplicated");

    f = fopen(path, "a");
    if (f) {
        fputs("time=2026-12-21 02:50\n", f);
        fclose(f);
    }
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "diag updated refreshes");
    CHECK(m.profile.n_ifaces == 5, "diag time row added");

    unlink(path);
    CHECK(usbi_poll(&m) == USBI_EVT_DISCONNECTED, "diag removal disconnects");
    CHECK(!usbi_has_active(&m), "diag cleared");
    rmdir(tmpdir);
    rmdir(root);
}

static void test_host_diag_tiered(void)
{
    char tmpl[] = "/tmp/usbi_diagt_XXXXXX";
    char *root = mkdtemp(tmpl);
    CHECK(root != NULL, "mkdtemp tiered diag");
    if (!root)
        return;

    char path[320];
    snprintf(path, sizeof path, "%s/v1_laptop_diag.txt", root);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL, "write tiered diag");
    if (!f)
        return;
    fputs("host=[redacted]\nos=macOS 26.5\narch=arm64\n"
          "level=deep\ncats=sys,pwr,sec\nredacted=1\n"
          "row=SYS|UPTIME|2d 4h 10m\n"
          "row=PWR|HEALTH|88% (4400/5000 mAh)\n"
          "row=MALFORMED_NO_PIPES\n"
          "row=SEC|FIREWALL|disabled\n"
          "note=INFO|DIAG_META|level=deep cats=sys,pwr,sec redact=on\n"
          "note=WARN|SEC_FW_OFF|Firewall is disabled.\n", f);
    for (int i = 0; i < USBI_MAX_DIAG_ROWS + 5; i++)
        fprintf(f, "row=USB|DEV%d|1234:%04X Test\n", i, i);
    fclose(f);

    usbi_profile_t p;
    CHECK(usbi_load_host_diag(path, &p) == 0, "load tiered diag");
    CHECK(strcmp(p.diag_level, "deep") == 0, "diag level parsed");
    CHECK(strcmp(p.diag_cats, "sys,pwr,sec") == 0, "diag cats parsed");
    CHECK(p.diag_redacted == 1, "diag redacted flag");
    CHECK(p.n_diag_rows == USBI_MAX_DIAG_ROWS, "diag rows capped");
    CHECK(strcmp(p.diag_rows[0].cat, "SYS") == 0 &&
          strcmp(p.diag_rows[0].label, "UPTIME") == 0 &&
          strcmp(p.diag_rows[0].value, "2d 4h 10m") == 0, "diag row 0 parsed");
    CHECK(strcmp(p.diag_rows[2].cat, "SEC") == 0 &&
          strcmp(p.diag_rows[2].label, "FIREWALL") == 0, "malformed row skipped");
    CHECK(p.n_notes == 2, "explicit notes replace legacy notes");
    CHECK(p.notes[0].severity == USBI_NOTE_INFO &&
          strcmp(p.notes[0].code, "DIAG_META") == 0, "info note parsed");
    CHECK(p.notes[1].severity == USBI_NOTE_WARN &&
          strcmp(p.notes[1].code, "SEC_FW_OFF") == 0, "warn note parsed");

    unlink(path);
    rmdir(root);
}

static void test_gadget_telemetry(void)
{
    char tmpl[] = "/tmp/usbi_gad_XXXXXX";
    char *root = mkdtemp(tmpl);
    CHECK(root != NULL, "mkdtemp gadget");
    if (!root)
        return;

    char p[320], cmd[400];
    snprintf(cmd, sizeof cmd, "mkdir -p '%s/sys/class/udc/13500000.otg_new' "
             "'%s/sys/class/power_supply/battery' '%s/sys/class/power_supply/usb' '%s/tmp'",
             root, root, root, root);
    CHECK(system(cmd) == 0, "mkdir gadget tree");

    snprintf(p, sizeof p, "%s/sys/class/udc/13500000.otg_new", root);
    wr_file(p, "state", "not attached\n");
    wr_file(p, "current_speed", "high-speed\n");
    wr_file(p, "maximum_speed", "high-speed\n");
    wr_file(p, "function", "configfs-gadget\n");
    snprintf(p, sizeof p, "%s/sys/class/power_supply/battery", root);
    wr_file(p, "status", "Charging\n");
    wr_file(p, "capacity", "82\n");
    snprintf(p, sizeof p, "%s/sys/class/power_supply/usb", root);
    wr_file(p, "online", "1\n");

    usbi_profile_t prof;
    CHECK(usbi_collect_gadget(root, &prof) == -1, "detached UDC returns -1");

    snprintf(p, sizeof p, "%s/sys/class/udc/13500000.otg_new", root);
    wr_file(p, "state", "configured\n");
    CHECK(usbi_collect_gadget(root, &prof) == 0, "configured UDC succeeds");
    CHECK(prof.is_gadget == 1, "gadget flag set");
    CHECK(strcmp(prof.manufacturer, "13500000.otg_new") == 0, "gadget UDC name");
    CHECK(strcmp(prof.product, "configured") == 0, "gadget state");
    CHECK(strcmp(prof.speed, "high-speed") == 0, "gadget speed");
    CHECK(strcmp(prof.max_power, "82% Charging") == 0, "gadget power");

    usbi_monitor_t m;
    usbi_init(&m, root);
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "gadget connect event");
    CHECK(usbi_has_active(&m) == 1, "gadget active");
    CHECK(m.profile.is_gadget == 1, "gadget profile active");

    /* Second poll while still attached should not re-emit CONNECT. */
    CHECK(usbi_poll(&m) == USBI_EVT_NONE, "gadget dedup");

    /* ADB host diag takes priority over passive gadget telemetry. */
    snprintf(p, sizeof p, "%s/tmp", root);
    wr_file(p, "v1_laptop_diag.txt", "host=mac\nos=macOS 15\ncpu=8 cores\n");
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "diag overrides gadget");
    CHECK(m.profile.is_host_diag == 1, "diag active over gadget");
    CHECK(m.profile.is_gadget == 0, "gadget flag cleared on diag");
    /* Subsequent poll with unchanged diag file keeps host diag active. */
    CHECK(usbi_poll(&m) == USBI_EVT_NONE, "diag stays active");
    CHECK(m.profile.is_host_diag == 1, "diag still active");

    /* Removing diag file falls back to live gadget telemetry. */
    char diagp[320];
    snprintf(diagp, sizeof diagp, "%s/tmp/v1_laptop_diag.txt", root);
    unlink(diagp);
    CHECK(usbi_poll(&m) == USBI_EVT_DISCONNECTED, "diag removal disconnects");
    CHECK(usbi_poll(&m) == USBI_EVT_CONNECTED, "falls back to gadget");
    CHECK(m.profile.is_gadget == 1, "gadget active after fallback");

    /* Detaching UDC clears active profile. */
    snprintf(p, sizeof p, "%s/sys/class/udc/13500000.otg_new", root);
    wr_file(p, "state", "not attached\n");
    CHECK(usbi_poll(&m) == USBI_EVT_DISCONNECTED, "gadget detach disconnects");
    CHECK(usbi_has_active(&m) == 0, "gadget cleared on detach");

    usbi_close(&m);
    rm_tree_cmd(root);
}

int main(void)
{
    test_helpers();
    test_raw_descriptors();
    test_monitor_lifecycle();
    test_anomalies();
    test_host_diag();
    test_host_diag_tiered();
    test_gadget_telemetry();
    if (fails) {
        fprintf(stderr, "usb_inspector: %d FAILED\n", fails);
        return 1;
    }
    printf("usb_inspector: all tests passed\n");
    return 0;
}
