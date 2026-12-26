#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/usbkit.h"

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

static void mkdir_p(const char *path)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, 0755);
            *p = '/';
        }
    }
    (void)mkdir(tmp, 0755);
}

static void touch_file(const char *path, const char *content)
{
    FILE *fp = fopen(path, "wb");
    if (fp) {
        if (content && content[0])
            fwrite(content, 1, strlen(content), fp);
        fclose(fp);
    }
}

int main(void)
{
    char tpl[] = "/tmp/v1usbkitXXXXXX";
    char *tmp = mkdtemp(tpl);
    if (!tmp)
        return 1;

    /* Set up fake ConfigFS lun.0 directory & fake SD card iso/ directory. */
    char lundir[512], isodir[512], f_file[512], f_ro[512], f_cd[512], f_rem[512];
    snprintf(lundir, sizeof lundir,
             "%s/sys/kernel/config/usb_gadget/adb_demo/functions/mass_storage.0/lun.0", tmp);
    snprintf(isodir, sizeof isodir, "%s/iso", tmp);
    mkdir_p(lundir);
    mkdir_p(isodir);

    snprintf(f_file, sizeof f_file, "%s/file", lundir);
    snprintf(f_ro, sizeof f_ro, "%s/ro", lundir);
    snprintf(f_cd, sizeof f_cd, "%s/cdrom", lundir);
    snprintf(f_rem, sizeof f_rem, "%s/removable", lundir);
    touch_file(f_file, "");
    touch_file(f_ro, "0\n");
    touch_file(f_cd, "0\n");
    touch_file(f_rem, "1\n");

    char iso1[512], img1[512], txt1[512];
    snprintf(iso1, sizeof iso1, "%s/systemrescue.iso", isodir);
    snprintf(img1, sizeof img1, "%s/memtest86.IMG", isodir);
    snprintf(txt1, sizeof txt1, "%s/notes.txt", isodir);
    touch_file(iso1, "FAKE_ISO_DATA_9660");
    touch_file(img1, "FAKE_IMG_DATA");
    touch_file(txt1, "ignored");

    usbkit_t uk;
    usbkit_init(&uk, tmp);

    /* 1. Mouse Jiggler zero-drift alternating +1/-1 px test */
    usbkit_jiggler_set(&uk, 1, 5000, 1000);
    check(usbkit_tick(&uk, 3000) == 0, "jiggler waits until interval elapses");
    check(usbkit_tick(&uk, 6000) == 1, "jiggler fires at 6000 ms");
    check(usbkit_tick(&uk, 11000) == 1, "jiggler fires second step at 11000 ms");
    check(usbkit_mouse_log_count(&uk) == 2, "2 mouse reports recorded");

    uint8_t m0[4], m1[4];
    usbkit_mouse_log_at(&uk, 0, m0);
    usbkit_mouse_log_at(&uk, 1, m1);
    check((int8_t)m0[1] == 1 && (int8_t)m1[1] == -1 && m0[0] == 0 && m1[0] == 0,
          "jiggler alternates +1 px and -1 px with zero buttons pressed (zero net drift)");

    /* 2. 1-Tap BIOS / Admin Key Presets + Ducky script execution */
    check(usbkit_preset_count() >= 10, "at least 10 field presets registered");
    check(usbkit_fire_preset(&uk, 2) == 0, "fires Boot Menu (F12) preset cleanly");
    check(hidkbd_log_count(uk.kbd) == 2, "F12 preset emits press + all-zero release");

    ducky_status_t dst;
    check(usbkit_run_script_text(&uk, "STRING hi\nENTER\n", &dst) == 0,
          "runs inline Ducky script through shared HID keyboard handle");
    check(hidkbd_log_count(uk.kbd) == 8, "h, i, ENTER each emit press+release (2 + 6 = 8)");

    /* 3. Live Read-Only ISO / IMG Scanner & Hot-Mount */
    usbkit_image_t imgs[8];
    int ni = usbkit_scan_images(isodir, imgs, 8);
    check(ni == 2, "scanner finds .iso and .IMG while ignoring .txt");
    check(strcmp(imgs[0].name, "memtest86.IMG") == 0 && imgs[0].is_iso == 0 &&
          strcmp(imgs[1].name, "systemrescue.iso") == 0 && imgs[1].is_iso == 1,
          "scanner sorts images A-Z and classifies ISO vs IMG");

    check(usbkit_mount_image(&uk, iso1) == 0, "hot-mounts systemrescue.iso via ConfigFS");
    char cur[256], cdval[16], roval[16];
    check(usbkit_read_mounted(&uk, cur, sizeof cur) == 0 && strcmp(cur, iso1) == 0,
          "lun.0/file holds mounted ISO path");

    FILE *fp = fopen(f_cd, "r");
    size_t n1 = fp ? fread(cdval, 1, sizeof cdval - 1, fp) : 0;
    if (fp) fclose(fp);
    cdval[n1] = '\0';
    fp = fopen(f_ro, "r");
    size_t n2 = fp ? fread(roval, 1, sizeof roval - 1, fp) : 0;
    if (fp) fclose(fp);
    roval[n2] = '\0';
    check(cdval[0] == '1' && roval[0] == '1', "ISO mounted strictly read-only with cdrom=1");

    check(usbkit_mount_image(&uk, img1) == 0, "hot-swaps to memtest86.IMG");
    fp = fopen(f_cd, "r");
    n1 = fp ? fread(cdval, 1, sizeof cdval - 1, fp) : 0;
    if (fp) fclose(fp);
    cdval[n1] = '\0';
    check(cdval[0] == '0', "IMG sets cdrom=0 while keeping ro=1");

    check(usbkit_eject_image(&uk) == 0, "hot-ejects mounted image");
    check(usbkit_read_mounted(&uk, cur, sizeof cur) == 0 && cur[0] == '\0',
          "lun.0/file cleared on eject");

    usbkit_close(&uk);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp);
    (void)system(cmd);

    printf("test_usbkit: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
