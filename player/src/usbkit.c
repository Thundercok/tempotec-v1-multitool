#include "usbkit.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* USB HID Keyboard usage IDs (USB HID Usage Tables, Section 10). */
#define KEY_ESC       0x29
#define KEY_F2        0x3B
#define KEY_F12       0x45
#define KEY_DELETE    0x4C
#define KEY_SPACE     0x2C
#define KEY_L         0x0F
#define KEY_Q         0x14
#define KEY_R         0x15

static const usbkit_preset_t k_presets[] = {
    { "bios_del",  "BIOS Setup (DEL)",        "Tap during POST",           0,                              KEY_DELETE },
    { "bios_f2",   "BIOS Setup (F2)",         "Laptops & NUCs",            0,                              KEY_F2 },
    { "boot_f12",  "Boot Menu (F12)",         "Pick USB / Rescue ISO",     0,                              KEY_F12 },
    { "boot_esc",  "Boot / GRUB (ESC)",       "HP / ASUS / GRUB menu",     0,                              KEY_ESC },
    { "cad",       "Ctrl + Alt + Del",        "Reboot / Security screen",  HID_MOD_LCTRL | HID_MOD_LALT,   KEY_DELETE },
    { "taskmgr",   "Task Manager",            "Ctrl + Shift + Esc",        HID_MOD_LCTRL | HID_MOD_LSHIFT, KEY_ESC },
    { "win_lock",  "Lock PC (Win + L)",       "Windows / Linux desktop",   HID_MOD_LGUI,                   KEY_L },
    { "mac_lock",  "Lock Mac (Ctrl+Cmd+Q)",   "macOS workstation",         HID_MOD_LCTRL | HID_MOD_LGUI,   KEY_Q },
    { "win_run",   "Run Prompt (Win + R)",    "Windows quick launcher",    HID_MOD_LGUI,                   KEY_R },
    { "mac_spot",  "Spotlight (Cmd + Space)", "macOS quick launcher",      HID_MOD_LGUI,                   KEY_SPACE },
};

#define N_PRESETS ((int)(sizeof k_presets / sizeof k_presets[0]))

void usbkit_init(usbkit_t *uk, const char *sysfs_root)
{
    if (!uk)
        return;
    memset(uk, 0, sizeof *uk);
    uk->mouse_fd = -1;
    uk->jiggle_every_ms = USBKIT_DEFAULT_JIGGLE_MS;
    uk->jiggle_dir = 1;
    if (sysfs_root && sysfs_root[0])
        snprintf(uk->sysfs_root, sizeof uk->sysfs_root, "%.*s",
                 (int)sizeof uk->sysfs_root - 1, sysfs_root);
    snprintf(uk->kbd_dev, sizeof uk->kbd_dev, "%s", USBKIT_DEFAULT_KBD_DEV);
    snprintf(uk->mouse_dev, sizeof uk->mouse_dev, "%s", USBKIT_DEFAULT_MOUSE_DEV);
}

void usbkit_close(usbkit_t *uk)
{
    if (!uk)
        return;
    if (uk->kbd) {
        hidkbd_close(uk->kbd);
        uk->kbd = NULL;
    }
    if (uk->mouse_fd >= 0) {
        close(uk->mouse_fd);
        uk->mouse_fd = -1;
    }
    uk->mouse_open = 0;
    uk->jiggle_on = 0;
}

void usbkit_set_devs(usbkit_t *uk, const char *kbd_dev, const char *mouse_dev)
{
    if (!uk)
        return;
    if (kbd_dev && kbd_dev[0])
        snprintf(uk->kbd_dev, sizeof uk->kbd_dev, "%.*s",
                 (int)sizeof uk->kbd_dev - 1, kbd_dev);
    if (mouse_dev && mouse_dev[0])
        snprintf(uk->mouse_dev, sizeof uk->mouse_dev, "%.*s",
                 (int)sizeof uk->mouse_dev - 1, mouse_dev);
}

void usbkit_pack_mouse(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel,
                       uint8_t out[USBKIT_MOUSE_REPORT_LEN])
{
    out[0] = (uint8_t)(buttons & 0x07u);
    out[1] = (uint8_t)dx;
    out[2] = (uint8_t)dy;
    out[3] = (uint8_t)wheel;
}

static int ensure_mouse(usbkit_t *uk)
{
    if (uk->mouse_open)
        return 0;
#ifdef PLAYER_DEVICE
    int fd = open(uk->mouse_dev, O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    uk->mouse_fd = fd;
#endif
    uk->mouse_open = 1;
    return 0;
}

int usbkit_mouse_move(usbkit_t *uk, uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel)
{
    if (!uk)
        return -1;
    if (ensure_mouse(uk) != 0)
        return -1;
    uint8_t rep[USBKIT_MOUSE_REPORT_LEN];
    usbkit_pack_mouse(buttons, dx, dy, wheel, rep);
#ifdef PLAYER_DEVICE
    ssize_t w = write(uk->mouse_fd, rep, USBKIT_MOUSE_REPORT_LEN);
    if (w != USBKIT_MOUSE_REPORT_LEN)
        return -1;
#else
    if (uk->mouse_log_n < USBKIT_MOUSE_LOG_CAP) {
        memcpy(uk->mouse_log[uk->mouse_log_n], rep, USBKIT_MOUSE_REPORT_LEN);
        uk->mouse_log_n++;
    }
#endif
    return 0;
}

void usbkit_jiggler_set(usbkit_t *uk, int on, long interval_ms, long now_ms)
{
    if (!uk)
        return;
    uk->jiggle_on = on != 0;
    if (interval_ms >= 1000L)
        uk->jiggle_every_ms = interval_ms;
    uk->last_jiggle_ms = now_ms;
}

int usbkit_tick(usbkit_t *uk, long now_ms)
{
    if (!uk || !uk->jiggle_on)
        return 0;
    if (now_ms - uk->last_jiggle_ms < uk->jiggle_every_ms)
        return 0;
    uk->last_jiggle_ms = now_ms;
    int8_t step = (int8_t)(uk->jiggle_dir >= 0 ? 1 : -1);
    uk->jiggle_dir = -uk->jiggle_dir;
    if (usbkit_mouse_move(uk, 0, step, 0, 0) != 0)
        return -1;
    uk->jiggle_count++;
    return 1;
}

int usbkit_preset_count(void)
{
    return N_PRESETS;
}

const usbkit_preset_t *usbkit_preset_get(int idx)
{
    if (idx < 0 || idx >= N_PRESETS)
        return NULL;
    return &k_presets[idx];
}

static int ensure_kbd(usbkit_t *uk)
{
    if (uk->kbd)
        return 0;
    uk->kbd = hidkbd_open(uk->kbd_dev);
    return uk->kbd ? 0 : -1;
}

int usbkit_fire_preset(usbkit_t *uk, int idx)
{
    if (!uk || idx < 0 || idx >= N_PRESETS)
        return -1;
    if (ensure_kbd(uk) != 0)
        return -1;
    hid_report_t rep;
    memset(&rep, 0, sizeof rep);
    rep.mod = k_presets[idx].mod;
    rep.keys[0] = k_presets[idx].key;
    return hidkbd_press(uk->kbd, &rep);
}

static int ducky_sink(void *ctx, const ducky_event_t *ev)
{
    usbkit_t *uk = (usbkit_t *)ctx;
    if (ev->kind == DUCKY_EV_KEYS) {
        return hidkbd_press(uk->kbd, &ev->rep) == 0 ? 0 : 1;
    }
    if (ev->kind == DUCKY_EV_DELAY && ev->ms > 0) {
#ifdef PLAYER_DEVICE
        struct timespec ts;
        ts.tv_sec = (time_t)(ev->ms / 1000u);
        ts.tv_nsec = (long)((ev->ms % 1000u) * 1000000L);
        nanosleep(&ts, NULL);
#endif
    }
    return 0;
}

int usbkit_run_script_text(usbkit_t *uk, const char *script, ducky_status_t *st)
{
    if (!uk || !script)
        return -1;
    ducky_summary_t sum;
    if (ducky_validate(script, &sum) != 0) {
        if (st)
            *st = sum.status;
        return -1;
    }
    if (ensure_kbd(uk) != 0) {
        if (st) {
            memset(st, 0, sizeof *st);
            snprintf(st->msg, sizeof st->msg, "HID keyboard endpoint unavailable");
        }
        return -1;
    }
    return ducky_run(script, ducky_sink, uk, st);
}

int usbkit_run_script_file(usbkit_t *uk, const char *path, ducky_status_t *st)
{
    if (!uk || !path || !path[0])
        return -1;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return -1;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    long sz = ftell(fp);
    if (sz < 0 || sz > 65536L || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return -1;
    }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    size_t rd = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[rd] = '\0';
    int rc = usbkit_run_script_text(uk, buf, st);
    free(buf);
    return rc;
}

static int ext_kind(const char *name, int *is_iso)
{
    const char *dot = strrchr(name, '.');
    if (!dot || !dot[1])
        return 0;
    char ext[8];
    size_t i = 0;
    for (dot++; dot[i] && i + 1 < sizeof ext; i++)
        ext[i] = (char)tolower((unsigned char)dot[i]);
    ext[i] = '\0';
    if (strcmp(ext, "iso") == 0) {
        *is_iso = 1;
        return 1;
    }
    if (strcmp(ext, "img") == 0 || strcmp(ext, "raw") == 0) {
        *is_iso = 0;
        return 1;
    }
    return 0;
}

static int cmp_img(const void *a, const void *b)
{
    const usbkit_image_t *ia = (const usbkit_image_t *)a;
    const usbkit_image_t *ib = (const usbkit_image_t *)b;
    return strcasecmp(ia->name, ib->name);
}

int usbkit_scan_images(const char *dir, usbkit_image_t *out, int max_out)
{
    if (!dir || !out || max_out <= 0)
        return 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && n < max_out) {
        if (de->d_name[0] == '.')
            continue;
        int is_iso = 0;
        if (!ext_kind(de->d_name, &is_iso))
            continue;
        char full[512];
        int fn = snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        if (fn < 0 || (size_t)fn >= sizeof full)
            continue;
        struct stat sb;
        if (stat(full, &sb) != 0 || !S_ISREG(sb.st_mode))
            continue;
        usbkit_image_t *im = &out[n++];
        memset(im, 0, sizeof *im);
        snprintf(im->name, sizeof im->name, "%.*s", (int)sizeof im->name - 1, de->d_name);
        snprintf(im->path, sizeof im->path, "%.*s", (int)sizeof im->path - 1, full);
        im->size_bytes = (unsigned long long)sb.st_size;
        im->is_iso = is_iso;
    }
    closedir(d);
    if (n > 1)
        qsort(out, (size_t)n, sizeof out[0], cmp_img);
    return n;
}

static int write_sysfs(const char *root, const char *rel, const char *val)
{
    char path[512];
    int n = snprintf(path, sizeof path, "%s%s", root ? root : "", rel);
    if (n < 0 || (size_t)n >= sizeof path)
        return -1;
    int fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
    if (fd < 0)
        return -1;
    size_t len = strlen(val);
    /* ConfigFSlun.0/file accepts "\n" or "" to eject. */
    ssize_t w = len > 0 ? write(fd, val, len) : write(fd, "\n", 1);
    int err = (w < 0);
    close(fd);
    return err ? -1 : 0;
}

#define LUN_BASE "/sys/kernel/config/usb_gadget/adb_demo/functions/mass_storage.0/lun.0"

int usbkit_mount_image(usbkit_t *uk, const char *image_path)
{
    if (!uk || !image_path || !image_path[0])
        return -1;
    struct stat sb;
    if (stat(image_path, &sb) != 0 || !S_ISREG(sb.st_mode))
        return -1;
    int is_iso = 0;
    (void)ext_kind(image_path, &is_iso);

    /* Eject previous backing file first before changing cdrom/ro attributes. */
    if (write_sysfs(uk->sysfs_root, LUN_BASE "/file", "") != 0)
        return -1;
    (void)write_sysfs(uk->sysfs_root, LUN_BASE "/removable", "1\n");
    if (write_sysfs(uk->sysfs_root, LUN_BASE "/ro", "1\n") != 0)
        return -1;
    (void)write_sysfs(uk->sysfs_root, LUN_BASE "/cdrom", is_iso ? "1\n" : "0\n");
    if (write_sysfs(uk->sysfs_root, LUN_BASE "/file", image_path) != 0)
        return -1;

    snprintf(uk->mounted_path, sizeof uk->mounted_path, "%.*s",
             (int)sizeof uk->mounted_path - 1, image_path);
    return 0;
}

int usbkit_eject_image(usbkit_t *uk)
{
    if (!uk)
        return -1;
    if (write_sysfs(uk->sysfs_root, LUN_BASE "/file", "") != 0)
        return -1;
    uk->mounted_path[0] = '\0';
    return 0;
}

int usbkit_read_mounted(const usbkit_t *uk, char *out, size_t cap)
{
    if (!uk || !out || cap == 0)
        return -1;
    out[0] = '\0';
    char path[512];
    int n = snprintf(path, sizeof path, "%s" LUN_BASE "/file", uk->sysfs_root);
    if (n < 0 || (size_t)n >= sizeof path)
        return -1;
    FILE *fp = fopen(path, "r");
    if (!fp)
        return -1;
    if (fgets(out, (int)cap, fp)) {
        size_t l = strlen(out);
        while (l > 0 && (out[l - 1] == '\n' || out[l - 1] == '\r'))
            out[--l] = '\0';
    }
    fclose(fp);
    return 0;
}

unsigned usbkit_mouse_log_count(const usbkit_t *uk)
{
    return uk ? uk->mouse_log_n : 0;
}

int usbkit_mouse_log_at(const usbkit_t *uk, unsigned idx,
                        uint8_t out[USBKIT_MOUSE_REPORT_LEN])
{
    if (!uk || !out || idx >= uk->mouse_log_n)
        return -1;
    memcpy(out, uk->mouse_log[idx], USBKIT_MOUSE_REPORT_LEN);
    return 0;
}
