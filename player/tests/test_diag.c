/* diag.c against a made-up /sys and /proc: what the V1 sees of itself. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "diag.h"
#include "settings.h"
#include "wifi_ui.h"

static int fails, passes;
static char root[64], state[96];
static long now = 1000;

static void check(int ok, const char *what)
{
    if (ok) {
        passes++;
    } else {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* Writes root/path, making the folders on the way. */
static void put(const char *path, const char *text)
{
    char p[300];
    snprintf(p, sizeof p, "%s%s", root, path);
    for (char *s = p + strlen(root) + 1; (s = strchr(s, '/')) != NULL; s++) {
        *s = '\0';
        mkdir(p, 0755);
        *s = '/';
    }
    FILE *f = fopen(p, "w");
    if (!f) {
        perror(p);
        exit(1);
    }
    fputs(text, f);
    fclose(f);
}

static void rm(const char *path)
{
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s%s'", root, path);
    if (system(cmd) != 0)
        exit(1);
}

static void tick(void)
{
    now += 2000;
    diag_tick(now);
}

/* Newest first: is there an event of this kind with this text in it? */
static int has(bb_ev_kind_t kind, const char *text)
{
    static bb_event_t ev[BB_MAX_EVENTS];
    int n = bb_get_events(diag_blackbox(), ev, BB_MAX_EVENTS), hits = 0;
    for (int i = 0; i < n; i++)
        hits += ev[i].kind == kind && strstr(ev[i].text, text) != NULL;
    return hits;
}

static int file_has(const char *path, const char *text)
{
    static char b[65536];
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    b[fread(b, 1, sizeof b - 1, f)] = '\0';
    fclose(f);
    return strstr(b, text) != NULL;
}

#define DEV "/sys/bus/usb/devices/1-1"

static void usb_plug(int whole)
{
    put(DEV "/idVendor", "046d\n");
    put(DEV "/idProduct", "c52b\n");
    put(DEV "/speed", "12\n");
    put(DEV "/product", "USB Receiver\n");
    put(DEV "/bDeviceClass", "00\n");
    put(DEV "/bNumConfigurations", "1\n");
    put(DEV "/bConfigurationValue", "1\n");
    put(DEV "/bNumInterfaces", "1\n");
    if (whole) {
        put("/sys/bus/usb/devices/1-1:1.0/bInterfaceNumber", "00\n");
        put("/sys/bus/usb/devices/1-1:1.0/bAlternateSetting", "00\n");
        put("/sys/bus/usb/devices/1-1:1.0/bInterfaceClass", "03\n");
        put("/sys/bus/usb/devices/1-1:1.0/bInterfaceSubClass", "01\n");
        put("/sys/bus/usb/devices/1-1:1.0/bInterfaceProtocol", "02\n");
        put("/sys/bus/usb/devices/1-1:1.0/bNumEndpoints", "00\n");
    }
}

static void usb_pull(void)
{
    rm(DEV);
    rm("/sys/bus/usb/devices/1-1:1.0");
}

static void test_boot(void)
{
    put("/proc/sys/kernel/random/boot_id", "aaaa-1\n");
    put("/proc/uptime", "31.50 20.00\n");
    put("/proc/stat", "cpu  100 0 100 800 0 0 0 0\n");
    diag_init(root, now);
    check(diag_blackbox()->boot_ms == 31500, "a new boot is timed from the kernel's start");
    diag_shutdown();
    diag_init(root, now);
    check(has(BB_EV_BOOT, "Player started again") == 1, "same boot: the player was only restarted");
    diag_shutdown();
    put("/proc/sys/kernel/random/boot_id", "bbbb-2\n");
    put("/proc/uptime", "4000.00 20.00\n");
    diag_init(root, now);
    check(diag_blackbox()->boot_ms == 31500, "a late start does not count as a boot time");
}

static void test_cpu(void)
{
    int before = diag_blackbox()->hist_count;
    put("/proc/stat", "cpu  130 0 145 825 0 0 0 0\n");   /* 75 of 100 ticks */
    for (int i = 0; i < 31; i++)
        tick();
    bb_observatory_t o;
    diag_observatory(0, &o);
    check(diag_blackbox()->hist_count == before + 1, "one sample a minute");
    check(o.cpu_pct == 75, "CPU use is what happened since the last sample");
}

static void test_links(void)
{
    put("/sys/class/bluetooth/hci0/x", "");
    tick();
    check(has(BB_EV_BT, "Bluetooth on") == 1, "Bluetooth on");
    put("/sys/class/bluetooth/hci0:11/x", "");
    tick();
    tick();
    check(has(BB_EV_BT, "Device joined, 1 connected") == 1, "a connection, told once");
    rm("/sys/class/bluetooth/hci0:11");
    tick();
    check(has(BB_EV_BT, "Device left, 0 connected") == 1, "the connection is gone");
    rm("/sys/class/bluetooth/hci0");
    tick();
    check(has(BB_EV_BT, "Bluetooth off") == 1, "Bluetooth off");

    wifi_open();
    put("/sys/class/net/wlan0/carrier", "1\n");
    tick();
    check(has(BB_EV_WIFI, "Wi-Fi on") == 1 && has(BB_EV_WIFI, "Joined a network") == 1, "Wi-Fi on and joined");
    put("/sys/class/net/wlan0/carrier", "0\n");
    tick();
    check(has(BB_EV_WIFI, "Link lost") == 1, "the link was lost");
}

static void test_scan(void)
{
    char err[80];
    wifi_test_clear_aps();
    check(diag_snap(NULL, err, sizeof err) != 0 && strstr(err, "nothing heard"), "no snapshot of nothing");
    wifi_test_add_ap_ex("Cafe", "02:00:00:00:00:01", 2412, "WPA2", -50, "[WPA2-PSK-CCMP]");
    tick();
    check(diag_radar()->n_blips == 0, "a list without a finished scan is not taken");
    unsigned done = wifi_scans_done();
    for (int i = 0; i < 100 && wifi_scans_done() == done; i++)
        wifi_tick(now += 200);
    check(wifi_scans_done() == done + 1, "the scan finished");
    diag_tick(now);
    check(diag_radar()->n_blips == 1 && diag_radar()->scan_seq == 1, "the scan is on the radar at once");
    tick();
    check(diag_radar()->scan_seq == 1, "and only once");
}

static void test_usb(void)
{
    usbfp_verdict_t v;
    check(diag_usb_last(&v, NULL) == 0, "nothing was plugged in yet");
    usb_plug(0);
    tick();
    check(diag_usb_last(&v, NULL) == 0, "waits for the interfaces");
    usb_plug(1);
    tick();
    check(diag_usb_last(&v, NULL) == 1 && v.status == USBFP_NEW_DEVICE, "a new device");
    usb_pull();
    tick();
    check(has(BB_EV_USB, "Unplugged 046d:c52b") == 1, "unplugged");
    usb_plug(1);
    tick();
    diag_usb_last(&v, NULL);
    check(v.status == USBFP_KNOWN_EXACT, "the same device is known");
    usb_pull();
    tick();

    usb_plug(0);                   /* the interfaces never come */
    for (int i = 0; i < 6; i++)
        tick();
    check(has(BB_EV_USB, "not all read") == 1, "a half-read device is told");
    usb_pull();
    tick();
    usb_plug(1);
    tick();
    diag_usb_last(&v, NULL);
    check(v.status == USBFP_KNOWN_EXACT, "and was not learned");
    usb_pull();
    tick();

    int n = diag_usb_known()->n;
    put("/sys/class/udc/x/state", "configured\n");
    tick();
    tick();
    check(has(BB_EV_USB, "Cable to a computer") == 1 && diag_usb_known()->n == n, "a computer is no USB device");
    put("/sys/class/udc/x/state", "not attached\n");
    tick();
    check(has(BB_EV_USB, "Computer gone") == 1, "the computer is gone");
}

static void test_notebook(void)
{
    char err[80] = "", text[80], dir[160], p[300];
    fl_session_meta_t m[4];
    check(diag_place("Quán cà phê", err, sizeof err) == 0, "a place");
    check(diag_note("tín hiệu tốt, \"góc\" #2", err, sizeof err) == 0, "a note");
    check(diag_snap(NULL, err, sizeof err) == 0, "a snapshot");
    diag_session_text(text, sizeof text);
    check(strcmp(text, "Quán cà phê, 2 entries") == 0, "the session in a few words");
    char id[24];
    snprintf(id, sizeof id, "%s", diag_session()->id);

    snprintf(dir, sizeof dir, "%s/card", root);
    check(diag_export(dir, err, sizeof err) == 0, "export");
    snprintf(p, sizeof p, "%s/%s.json", dir, id);
    check(file_has(p, "Cafe") && file_has(p, "\\\"góc\\\" #2"), "the session is in the export");
    snprintf(p, sizeof p, "%s/blackbox.json", dir);
    check(file_has(p, "Bluetooth on"), "the black box is in the export");
    check(diag_export("/nonexistent/x", err, sizeof err) != 0, "no card: export says so");
    snprintf(p, sizeof p, "%s/report", root);
    check(diag_report(p) == 0 && file_has(p, "\"ssid\": \"Cafe\"") && file_has(p, "\"usb_known\": 1"), "report");

    diag_shutdown();
    diag_init(root, now);
    check(diag_session() && strcmp(diag_session()->id, id) == 0 && diag_session()->n_entries == 2,
          "the session is still open after a restart");
    check(has(BB_EV_BT, "Bluetooth on") == 1, "and the black box is kept");

    diag_place("A", err, sizeof err);
    diag_place("B", err, sizeof err);   /* the same second */
    check(diag_sessions(m, 4) == 3, "a new place never writes over an older one");
    int rc = 0;
    for (int i = 0; i < FL_MAX_ENTRIES + 1; i++)
        rc = diag_note("x", err, sizeof err);
    check(rc != 0 && strstr(err, "session full"), "a full session says so");
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/test_diag.XXXXXX");
    if (!mkdtemp(root))
        return 1;
    snprintf(state, sizeof state, "%s/state", root);
    mkdir(state, 0755);
    settings_set_dir(state);
    test_boot();
    test_cpu();
    test_links();
    test_scan();
    test_usb();
    test_notebook();
    diag_shutdown();
    rm("");
    printf("diag: %d passed, %d failed\n", passes, fails);
    return fails != 0;
}
