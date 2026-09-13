#include "diag.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "settings.h"
#include "wifi_ui.h"

#define POLL_MS 2000
#define SAMPLE_MS 60000            /* 120 samples: the last two hours */
#define SAVE_MS (10 * 60000L)      /* flash wears */
#define USB_TRIES 5                /* polls until all interfaces of a device are there */
#define BOOT_MAX_MS 180000         /* later than this is a restart, whatever boot_id says */

static char root[256];
static blackbox_t bb;
static wifiradar_t radar;
static usbfp_db_t known;
static fl_session_t field;
static int have_field;

static v1_sysinfo_t sys;
static unsigned long long cpu_busy, cpu_total;
static long poll_at, sample_at, save_at;
static int dirty;

static int wifi_was, link_was, bt_was, conn_was;
static unsigned scans_was;

static usbi_monitor_t usb;
static usbi_profile_t usb_prof;
static usbfp_verdict_t usb_verdict;
static usbfp_terminal_t usb_term;
static int usb_seen, usb_wait;
static char usb_id[32];

static long unix_now(void)
{
    return (long)time(NULL);
}

static void event(bb_ev_kind_t kind, long now, const char *text)
{
    bb_log_event(&bb, kind, now, unix_now(), text);
    dirty = 1;
}

/* The first line of root/name. */
static int read_line(const char *name, char *out, size_t cap)
{
    char p[400];
    snprintf(p, sizeof p, "%s%s", root, name);
    out[0] = '\0';
    FILE *f = fopen(p, "r");
    if (!f)
        return -1;
    int ok = fgets(out, (int)cap, f) != NULL;
    fclose(f);
    out[strcspn(out, "\r\n")] = '\0';
    return ok ? 0 : -1;
}

static void field_dir(char *out, size_t cap)
{
    settings_path(out, (unsigned)cap, "field");
}

static void save_all(void)
{
    char p[1024];
    settings_path(p, sizeof p, "blackbox");
    if (bb_save(&bb, p) == 0)
        dirty = 0;
}

/* CPU use since the last call, 0..100; -1 the first time. */
static int cpu_pct(void)
{
    char line[160];
    unsigned long long busy, total;
    if (read_line("/proc/stat", line, sizeof line) != 0 ||
        v1_sys_parse_cpu(line, &busy, &total) != 0)
        return -1;
    int pct = -1;
    if (cpu_total && total > cpu_total && busy >= cpu_busy)
        pct = (int)((busy - cpu_busy) * 100 / (total - cpu_total));
    cpu_busy = busy;
    cpu_total = total;
    return pct;
}

static void sample(long now)
{
    int pct = cpu_pct();
    v1_sysinfo_quick(&sys);
    if (pct >= 0) {                /* the first time there is nothing to compare with */
        bb_sample_sysinfo(&bb, now, unix_now(), &sys, pct);
        dirty = 1;
    }
    char p[1024];
    settings_path(p, sizeof p, "faults.log");
    if (bb_ingest_faults(&bb, p, now, unix_now()) > 0)
        dirty = 1;
}

/* ---- what changed ---- */

static void wifi_look(long now)
{
    int on = wifi_radio_on() != 0;
    char s[64];
    if (on != wifi_was)
        event(BB_EV_WIFI, now, on ? "Wi-Fi on" : "Wi-Fi off");
    /* carrier: 1 while joined to a network; not readable while wlan0 is down. */
    int link = on && read_line("/sys/class/net/wlan0/carrier", s, sizeof s) == 0 && s[0] == '1';
    if (link && !link_was) {
        char name[34];
        wifi_refresh_link();
        wifi_link_label(name, sizeof name);
        if (strcmp(name, "Off") == 0)
            name[0] = '\0';
        snprintf(s, sizeof s, "Joined %.33s", name[0] ? name : "a network");
        event(BB_EV_WIFI, now, s);
    } else if (!link && link_was && on) {
        event(BB_EV_WIFI, now, "Link lost");
    }
    wifi_was = on;
    link_was = link;
}

/* At once, not at the next poll: opening the Wi-Fi screen empties the list. */
static void scan_look(long now)
{
    static wifi_ap_info_t ap[WR_MAX_BLIPS];
    int n = 0;
    if (wifi_scans_done() == scans_was)
        return;
    scans_was = wifi_scans_done();
    while (n < WR_MAX_BLIPS && wifi_get_ap(n, &ap[n]) == 0)
        n++;
    wr_ingest_scan(&radar, ap, n, now);
}

/* /sys/class/bluetooth has "hci0" while the chip runs and "hci0:11" for every
 * connection. */
static void bt_look(long now)
{
    char p[300], s[48];
    int on = 0, conn = 0;
    snprintf(p, sizeof p, "%s/sys/class/bluetooth", root);
    DIR *d = opendir(p);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (strncmp(de->d_name, "hci", 3) != 0)
                continue;
            if (strchr(de->d_name, ':'))
                conn++;
            else
                on = 1;
        }
        closedir(d);
    }
    if (on != bt_was)
        event(BB_EV_BT, now, on ? "Bluetooth on" : "Bluetooth off");
    if (conn != conn_was && on) {
        snprintf(s, sizeof s, "%s, %d connected", conn > conn_was ? "Device joined" : "Device left", conn);
        event(BB_EV_BT, now, s);
    }
    bt_was = on;
    conn_was = conn;
}

/* The kernel shows a device before its interfaces. Learned half, it would look
 * changed the next time. */
static int usb_complete(const usbi_profile_t *p)
{
    int want = p->declared_ifaces < USBI_MAX_IFACES ? p->declared_ifaces : USBI_MAX_IFACES;
    return want > 0 && p->n_ifaces >= want && !p->removed_mid_scan;
}

static void usb_settle(long now)
{
    char p[1024], s[64];
    if (usbi_collect_sysfs(root, usb_id, &usb_prof) != 0) {
        usb_wait = 0;              /* gone already */
        return;
    }
    int whole = usb_complete(&usb_prof);
    if (!whole && --usb_wait > 0)
        return;
    usb_wait = 0;
    usb_seen = 1;
    usbfp_inspect(&known, &usb_prof, unix_now(), whole, &usb_verdict);
    usbfp_build_terminal(&usb_prof, &usb_verdict, &usb_term);
    snprintf(s, sizeof s, "%.48s%s", usb_verdict.summary, whole ? "" : ", not all read");
    event(BB_EV_USB, now, s);
    if (whole) {
        settings_path(p, sizeof p, "usb_known");
        (void)usbfp_save(&known, p);
    }
}

static void usb_look(long now)
{
    static int computer;
    char s[64];
    usbi_event_t ev = usbi_poll(&usb);
    if (ev == USBI_EVT_CONNECTED) {
        /* The other way round: the V1 is the device. Nothing to fingerprint. */
        if (usb.profile.is_gadget || usb.profile.is_host_diag) {
            if (!computer)
                event(BB_EV_USB, now, "Cable to a computer");
            computer = 1;
            return;
        }
        computer = 0;
        snprintf(usb_id, sizeof usb_id, "%s", usb.active_id);
        usb_wait = USB_TRIES;
    } else if (ev == USBI_EVT_DISCONNECTED) {
        if (computer) {
            event(BB_EV_USB, now, "Computer gone");
        } else if (usb_id[0]) {
            snprintf(s, sizeof s, "Unplugged %04x:%04x", usb_prof.vid, usb_prof.pid);
            event(BB_EV_USB, now, s);
        }
        computer = 0;
        usb_wait = 0;
        usb_id[0] = '\0';
    }
    if (usb_wait)
        usb_settle(now);
}

/* ---- life ---- */

static void boot_look(long now)
{
    char id[64], old[64] = "", up[64], p[1024];
    settings_path(p, sizeof p, "boot_id");
    FILE *f = fopen(p, "r");
    if (f) {
        if (!fgets(old, sizeof old, f))
            old[0] = '\0';
        fclose(f);
        old[strcspn(old, "\r\n")] = '\0';
    }
    if (read_line("/proc/sys/kernel/random/boot_id", id, sizeof id) == 0 &&
        read_line("/proc/uptime", up, sizeof up) == 0 && strcmp(id, old) != 0) {
        long ms = (long)(atof(up) * 1000);
        settings_write("boot_id", id);
        if (ms > 0 && ms < BOOT_MAX_MS) {
            bb_record_boot(&bb, (unsigned)ms, unix_now());
            dirty = 1;
            return;
        }
    }
    event(BB_EV_BOOT, now, "Player started again");
}

void diag_init(const char *sysroot, long now)
{
    char p[1100], id[32];
    snprintf(root, sizeof root, "%s", sysroot ? sysroot : "");
    settings_path(p, sizeof p, "blackbox");
    (void)bb_load(&bb, p);         /* none yet: empty */
    settings_path(p, sizeof p, "usb_known");
    (void)usbfp_load(&known, p);
    wr_init(&radar);

    have_field = 0;
    settings_path(p, sizeof p, "field_open");
    FILE *f = fopen(p, "r");
    if (f) {
        if (fgets(id, sizeof id, f)) {
            size_t n;
            id[strcspn(id, "\r\n")] = '\0';
            field_dir(p, sizeof p);
            n = strlen(p);
            snprintf(p + n, sizeof p - n, "/%s.fls", id);
            have_field = id[0] && !strchr(id, '/') && fl_load_session(p, &field) == 0;
        }
        fclose(f);
    }

    wifi_was = link_was = bt_was = conn_was = 0;
    scans_was = wifi_scans_done();
    cpu_busy = cpu_total = 0;
    usb_seen = usb_wait = 0;
    usb_id[0] = '\0';
    usbi_init(&usb, root);
    boot_look(now);
    sample(now);                   /* only the starting point for the CPU, and old faults */
    poll_at = now;
    sample_at = now + SAMPLE_MS;
    save_at = now + SAVE_MS;
}

void diag_tick(long now)
{
    scan_look(now);
    if (now < poll_at)
        return;
    poll_at = now + POLL_MS;
    wifi_look(now);
    bt_look(now);
    usb_look(now);
    if (now >= sample_at) {
        sample_at = now + SAMPLE_MS;
        sample(now);
    }
    if (dirty && now >= save_at) {
        save_at = now + SAVE_MS;
        save_all();
    }
}

void diag_shutdown(void)
{
    if (dirty)
        save_all();
    usbi_close(&usb);
}

/* ---- notebook ---- */

static int fail(char *err, size_t cap, const char *why)
{
    snprintf(err, cap, "%s", why);
    return -1;
}

static int field_save(char *err, size_t cap)
{
    char dir[1024];
    field_dir(dir, sizeof dir);
    if (mkdir(dir, 0755) != 0 && errno != EEXIST)
        return fail(err, cap, "cannot make the notebook folder");
    if (fl_save_session(&field, dir) != 0)
        return fail(err, cap, "cannot write the notebook");
    return settings_write("field_open", field.id) == 0 ? 0 : fail(err, cap, "cannot write the notebook");
}

int diag_place(const char *name, char *err, size_t cap)
{
    char base[16], id[24], p[1100];
    time_t t = time(NULL);
    struct tm tm;
    size_t n;
    if (!localtime_r(&t, &tm) || !strftime(base, sizeof base, "%Y%m%d-%H%M%S", &tm))
        snprintf(base, sizeof base, "session");
    snprintf(id, sizeof id, "%s", base);
    field_dir(p, sizeof p);
    n = strlen(p);
    /* The clock can be set back: never write over an older session. */
    for (int i = 2; i < 100; i++) {
        struct stat sb;
        snprintf(p + n, sizeof p - n, "/%s.fls", id);
        if (stat(p, &sb) != 0)
            break;
        snprintf(id, sizeof id, "%s-%d", base, i);
    }
    fl_session_start(&field, id, name, name, (long)t);
    have_field = 1;
    return field_save(err, cap);
}

static int field_need(char *err, size_t cap)
{
    if (!have_field)
        return diag_place("Here", err, cap);
    return 0;
}

int diag_note(const char *text, char *err, size_t cap)
{
    if (field_need(err, cap) != 0)
        return -1;
    if (fl_add_note(&field, unix_now(), text) != 0)
        return fail(err, cap, field.n_entries >= FL_MAX_ENTRIES ? "session full, start a new place" : "empty note");
    return field_save(err, cap);
}

int diag_snap(const blescan_t *ble, char *err, size_t cap)
{
    static wifi_ap_info_t ap[WR_MAX_BLIPS];
    int n = 0;
    while (n < WR_MAX_BLIPS && wifi_get_ap(n, &ap[n]) == 0)
        n++;
    if (n == 0 && (!ble || ble->n == 0))
        return fail(err, cap, "nothing heard: open a radar first");
    if (field_need(err, cap) != 0)
        return -1;
    int bad = 0;
    if (n)
        bad |= fl_add_wifi_snapshot(&field, unix_now(), ap, n);
    if (ble && ble->n)
        bad |= fl_add_ble_snapshot(&field, unix_now(), ble->d, ble->n);
    if (bad)
        return fail(err, cap, "session full, start a new place");
    return field_save(err, cap);
}

int diag_export(const char *dir, char *err, size_t cap)
{
    char p[1100];
    if (mkdir(dir, 0755) != 0 && errno != EEXIST)
        return fail(err, cap, "cannot write to the card");
    snprintf(p, sizeof p, "%s/blackbox.json", dir);
    int bad = bb_export_json(&bb, p);
    if (have_field) {
        snprintf(p, sizeof p, "%s/%s.json", dir, field.id);
        bad |= fl_export_json(&field, p);
        snprintf(p, sizeof p, "%s/%s.csv", dir, field.id);
        bad |= fl_export_csv(&field, p);
    }
    return bad ? fail(err, cap, "cannot write to the card") : 0;
}

int diag_sessions(fl_session_meta_t *out, int max_out)
{
    char dir[1024];
    field_dir(dir, sizeof dir);
    return fl_list_sessions(dir, out, max_out);
}

void diag_session_text(char *out, size_t cap)
{
    if (!have_field)
        snprintf(out, cap, "%s", "");
    else
        snprintf(out, cap, "%s, %d %s", field.zone, field.n_entries,
                 field.n_entries == 1 ? "entry" : "entries");
}

/* ---- reading ---- */

int diag_report(const char *path)
{
    static const char *const flag[] = {"new", "gone", "same name", "mixed security", "hopped", "open",
                                       "5 GHz", "signal jump", "security changed"};
    bb_observatory_t o;
    wr_event_t ev[WR_MAX_EVENTS];
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    diag_observatory(0, &o);
    fprintf(f, "{\n  \"uptime_s\": %llu, \"boot_ms\": %u, \"cpu\": %d, \"mem\": %d, \"batt\": %d, \"mv\": %d,\n"
               "  \"wifi_on\": %d, \"bt_on\": %d, \"usb_on\": %d, \"crashes\": %u, \"sound_breaks\": %u,\n",
            o.uptime_s, o.boot_ms, o.cpu_pct, o.mem_pct, o.batt_pct, o.batt_mv, o.wifi_on, o.bt_on,
            o.usb_on, bb.crash_count, bb.audio_count);
    fprintf(f, "  \"radar\": {\"scans\": %u, \"active\": %d, \"ghosts\": %d, \"open\": %d, \"clean_ch\": %d, \"seen\": [",
            radar.scan_seq, radar.stats.n_active, radar.stats.n_ghosts, radar.stats.n_open,
            radar.stats.cleanest_24);
    for (int i = 0; i < radar.n_blips; i++) {
        const wr_blip_t *b = &radar.blips[i];
        fprintf(f, "%s\n    {\"ssid\": ", i ? "," : "");
        bb_json_str(f, b->ssid);
        fprintf(f, ", \"bssid\": ");
        bb_json_str(f, b->bssid);
        fprintf(f, ", \"ch\": %d, \"dbm\": %d, \"sec\": ", b->channel, b->smooth_rssi);
        bb_json_str(f, b->sec);
        fprintf(f, ", \"flags\": [");
        for (unsigned k = 0, c = 0; k < sizeof flag / sizeof flag[0]; k++)
            if (b->flags & (1u << k))
                fprintf(f, "%s\"%s\"", c++ ? ", " : "", flag[k]);
        fprintf(f, "]}");
    }
    fprintf(f, "],\n    \"events\": [");
    int n = wr_get_events(&radar, ev, WR_MAX_EVENTS);
    for (int i = 0; i < n; i++) {
        fprintf(f, "%s\n    {\"at_ms\": %ld, \"what\": \"%s\", \"ssid\": ", i ? "," : "", ev[i].at_ms,
                wr_event_kind_label(ev[i].kind));
        bb_json_str(f, ev[i].ssid);
        fprintf(f, ", \"detail\": ");
        bb_json_str(f, ev[i].detail);
        fprintf(f, "}");
    }
    fprintf(f, "]},\n  \"usb_last\": [");
    for (int i = 0; usb_seen && i < usb_term.n_lines; i++) {
        fprintf(f, "%s\n    ", i ? "," : "");
        bb_json_str(f, usb_term.lines[i]);
    }
    fprintf(f, "],\n  \"usb_known\": %d,\n  \"session\": ", known.n);
    diag_session_text(tmp, sizeof tmp);
    bb_json_str(f, tmp);
    fprintf(f, "\n}\n");
    int bad = ferror(f);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (fclose(f) != 0 || bad || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

const blackbox_t *diag_blackbox(void) { return &bb; }
const wifiradar_t *diag_radar(void) { return &radar; }
const usbfp_db_t *diag_usb_known(void) { return &known; }
const fl_session_t *diag_session(void) { return have_field ? &field : NULL; }

int diag_usb_last(usbfp_verdict_t *v, usbfp_terminal_t *term)
{
    if (!usb_seen)
        return 0;
    if (v)
        *v = usb_verdict;
    if (term)
        *term = usb_term;
    return 1;
}

void diag_observatory(unsigned fact, bb_observatory_t *out)
{
    v1_sysinfo_quick(&sys);
    bb_observatory(&bb, &sys, wifi_was, bt_was, usbi_has_active(&usb), fact, out);
}
