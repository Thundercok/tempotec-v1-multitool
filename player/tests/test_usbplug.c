/* Host check of usbplug.c: parsers, formats, and sampling a fake sysfs,
 * configfs and /proc tree. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "usbplug.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static void put(const char *root, const char *rel, const char *text)
{
    char path[1024], dir[1024];
    snprintf(path, sizeof path, "%s%s", root, rel);
    snprintf(dir, sizeof dir, "%s", path);
    for (char *p = dir + strlen(root) + 1; *p; p++)
        if (*p == '/') {
            *p = '\0';
            mkdir(dir, 0755);
            *p = '/';
        }
    FILE *f = fopen(path, "w");
    if (!f) {
        printf("FAIL cannot write %s\n", path);
        fails++;
        return;
    }
    fputs(text, f);
    fclose(f);
}

int main(void)
{
    check(usbplug_host_from_state("configured\n") == UP_HOST_CONFIGURED, "state: configured");
    check(usbplug_host_from_state("not attached") == UP_HOST_NONE, "state: not attached");
    check(usbplug_host_from_state("powered\n") == UP_HOST_NONE, "state: powered");
    check(usbplug_host_from_state("addressed") == UP_HOST_ENUM, "state: addressed");
    check(usbplug_host_from_state("suspended") == UP_HOST_SUSPENDED, "state: suspended");
    check(usbplug_host_from_state("configure") == UP_HOST_UNKNOWN, "state: a prefix is not a match");
    check(usbplug_host_from_state("") == UP_HOST_UNKNOWN && usbplug_host_from_state(NULL) == UP_HOST_UNKNOWN,
          "state: empty or missing is unknown");

    unsigned long long rd = 0, wr = 0;
    check(usbplug_parse_blkstat("    1234        5    98765     4000      321        7   246802     9000        0     1200    13000",
                                &rd, &wr) == 0 && rd == 98765 && wr == 246802,
          "blkstat: sectors read (3) and written (7)");
    check(usbplug_parse_blkstat("1 2 3 4 5 6", &rd, &wr) == -1, "blkstat: too few fields");
    check(usbplug_parse_blkstat("1 2 x 4 5 6 7", &rd, &wr) == -1, "blkstat: not a number");

    int pid = 0, ppid = 0;
    char comm[32];
    check(usbplug_parse_procstat("412 (adbd) S 1 412 412 0 -1", &pid, comm, sizeof comm, &ppid) == 0 &&
              pid == 412 && ppid == 1 && strcmp(comm, "adbd") == 0,
          "procstat: pid, comm, ppid");
    check(usbplug_parse_procstat("77 (a) b (c)) R 412 77", &pid, comm, sizeof comm, &ppid) == 0 &&
              pid == 77 && ppid == 412 && strcmp(comm, "a) b (c)") == 0,
          "procstat: comm with spaces and parentheses runs to the last ')'");
    check(usbplug_parse_procstat("garbage", &pid, comm, sizeof comm, &ppid) == -1, "procstat: garbage");

    check(usbplug_rate_kbs(1000, 1000 + 2048 * 3, 1000) == 3072, "rate: 3 MiB in 1 s = 3072 KB/s");
    check(usbplug_rate_kbs(1000, 1000 + 2048, 2000) == 512, "rate: 1 MiB in 2 s = 512 KB/s");
    check(usbplug_rate_kbs(5000, 4000, 1000) == 0, "rate: counter went back -> 0");
    check(usbplug_rate_kbs(0, 100, 0) == 0, "rate: no time -> 0");

    char b[32];
    usbplug_fmt_size(1024, b, sizeof b);
    check(strcmp(b, "512 KB") == 0, "size: 1024 sectors = 512 KB");
    usbplug_fmt_size(2048ULL * 12 + 1024 * 2 / 5, b, sizeof b);
    check(strncmp(b, "12.", 3) == 0 && strstr(b, " MB"), "size: about 12 MB");
    usbplug_fmt_size(2048ULL * 1024 * 3 / 2, b, sizeof b);
    check(strcmp(b, "1.5 GB") == 0, "size: 1.5 GB");
    usbplug_fmt_rate(740, b, sizeof b);
    check(strcmp(b, "740 KB/s") == 0, "rate text: KB/s");
    usbplug_fmt_rate(3277, b, sizeof b);
    check(strcmp(b, "3.2 MB/s") == 0, "rate text: MB/s");

    /* A fake tree: one UDC, the adb_demo gadget bound, adbd with two
     * children, an unrelated process, and the card's block stat. */
    char root[] = "/tmp/usbplug-XXXXXX";
    if (!mkdtemp(root)) {
        printf("FAIL mkdtemp\n");
        return 1;
    }
    usbplug_sample_t s;
    usbplug_sample(root, &s);
    check(!s.udc_ok && s.host == UP_HOST_UNKNOWN && s.gadget_bound == -1 &&
              s.adbd_pid == 0 && s.adb_shells == 0 && !s.blk_ok,
          "empty tree: everything unknown");
    check(strcmp(usbplug_host_text(&s), "CABLE IN · HOST UNKNOWN") == 0, "empty tree: host unknown text");

    put(root, "/sys/class/udc/13500000.otg_new/state", "configured\n");
    put(root, "/sys/kernel/config/usb_gadget/adb_demo/UDC", "13500000.otg_new\n");
    put(root, "/proc/1/stat", "1 (init) S 0 1 1 0 -1\n");
    put(root, "/proc/412/stat", "412 (adbd) S 1 412 412 0 -1\n");
    put(root, "/proc/900/stat", "900 (sh) S 412 900 900 0 -1\n");
    put(root, "/proc/901/stat", "901 (player) S 412 901 901 0 -1\n");
    put(root, "/proc/950/stat", "950 (sh) S 1 950 950 0 -1\n");
    put(root, "/proc/self/stat", "not a pid dir\n");
    put(root, "/sys/block/mmcblk0/stat", "10 0 800 5 20 0 4096 9 0 10 14\n");
    usbplug_sample(root, &s);
    check(s.udc_ok && strcmp(s.udc_state, "configured") == 0 && s.host == UP_HOST_CONFIGURED,
          "udc state read: configured");
    check(s.gadget_bound == 1, "adb_demo bound");
    check(s.adbd_pid == 412 && s.adb_shells == 2, "adbd found, 2 children");
    check(s.blk_ok && s.sect_read == 800 && s.sect_written == 4096, "card stat read");
    check(strcmp(usbplug_host_text(&s), "COMPUTER · ADB SHELL OPEN") == 0, "host text: adb shell wins");

    put(root, "/proc/900/stat", "900 (sh) S 1 900 900 0 -1\n");
    put(root, "/proc/901/stat", "901 (player) S 1 901 901 0 -1\n");
    put(root, "/sys/class/udc/13500000.otg_new/state", "not attached\n");
    put(root, "/sys/kernel/config/usb_gadget/adb_demo/UDC", "\n");
    usbplug_sample(root, &s);
    check(s.adb_shells == 0 && s.host == UP_HOST_NONE && s.gadget_bound == 0,
          "no children, not attached, gadget unbound");
    check(strcmp(usbplug_host_text(&s), "NO DATA LINK (CHARGER?)") == 0, "host text: no data link");

    char cmd[1100];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd) != 0)
        printf("note: could not remove %s\n", root);

    if (fails)
        printf("usbplug: %d FAILED\n", fails);
    else
        printf("usbplug: all checks OK\n");
    return fails ? 1 : 0;
}
