#include "sysinfo.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_uptime_loadavg(void)
{
    unsigned long long secs = 0;
    assert(v1_sys_parse_uptime("12345.67 9000.12\n", &secs) == 0);
    assert(secs == 12345ULL);
    assert(v1_sys_parse_uptime("", &secs) == -1);
    assert(v1_sys_parse_uptime("abc", &secs) == -1);

    unsigned load[3] = {0, 0, 0};
    assert(v1_sys_parse_loadavg("0.52 0.48 0.40 1/97 1234\n", load) == 3);
    assert(load[0] == 52 && load[1] == 48 && load[2] == 40);
    assert(v1_sys_parse_loadavg("3.1 10.05 0.9", load) == 3);
    assert(load[0] == 310 && load[1] == 1005 && load[2] == 90);
    assert(v1_sys_parse_loadavg("", load) == 0);
}

static void test_meminfo(void)
{
    static const char sample[] =
        "MemTotal:          61432 kB\n"
        "MemFree:            2048 kB\n"
        "MemAvailable:      20480 kB\n"
        "Buffers:            1024 kB\n"
        "Cached:             8192 kB\n"
        "SwapCached:            0 kB\n"
        "SwapTotal:             0 kB\n"
        "SwapFree:              0 kB\n";
    v1_sysinfo_t s;
    memset(&s, 0, sizeof s);
    int n = v1_sys_parse_meminfo(sample, &s);
    assert(n == 7);
    assert(s.mem_total_kb == 61432ULL);
    assert(s.mem_free_kb == 2048ULL);
    assert(s.mem_avail_kb == 20480ULL);
    assert(s.buffers_kb == 1024ULL);
    assert(s.cached_kb == 8192ULL);
    assert(s.swap_total_kb == 0ULL);
    assert(v1_sys_parse_meminfo("nothing here\n", &s) == 0);
}

static void test_cpuinfo(void)
{
    static const char sample[] =
        "system type\t\t: XBurst X1600\n"
        "processor\t\t: 0\n"
        "cpu model\t\t: Ingenic XBurst(R) X1600 V0.1\n"
        "BogoMIPS\t\t: 1200.00\n";
    char model[64];
    int ncpus = 0;
    assert(v1_sys_parse_cpuinfo(sample, model, &ncpus) > 0);
    assert(strcmp(model, "Ingenic XBurst(R) X1600 V0.1") == 0);
    assert(ncpus == 1);
    assert(v1_sys_parse_cpuinfo("", model, &ncpus) == 0);
}

static void test_mounts(void)
{
    static const char sample[] =
        "rootfs / rootfs rw 0 0\n"
        "proc /proc proc rw,relatime 0 0\n"
        "tmpfs /tmp tmpfs rw 0 0\n"
        "/dev/root /usr/data ext4 ro,relatime 0 0\n"
        "/dev/mmcblk0p1 /card exfat rw,relatime,noatime 0 0\n"
        "/dev/sda1 /mnt/usb vfat rw,relatime 0 0\n";
    v1_sys_mount_t m[V1_SYS_MAX_MOUNTS];
    int n = v1_sys_parse_mounts(sample, m, V1_SYS_MAX_MOUNTS);
    assert(n == 3);
    assert(strcmp(m[0].mount, "/usr/data") == 0);
    assert(m[0].readonly == 1);
    assert(strcmp(m[1].mount, "/card") == 0);
    assert(strcmp(m[1].fstype, "exfat") == 0);
    assert(m[1].readonly == 0);   /* "noatime" must not count as "ro" */
    assert(strcmp(m[2].dev, "/dev/sda1") == 0);

    /* The cap is respected. */
    assert(v1_sys_parse_mounts(sample, m, 2) == 2);
}

static void test_proc_stat(void)
{
    /* Field 24 (rss) is 1500 pages; page size 4 KB. comm holds a space and
     * a ')' to check the last-')' rule. */
    static const char sample[] =
        "4242 (my (odd) proc) S 1 4242 4242 0 -1 4194560 100 0 0 0 "
        "12 7 0 0 20 0 3 0 99 12345678 1500 4294967295 0 0 0 0 0 0 0 0 0 "
        "0 0 17 1 0 0 0 0 0 0 0 0 0 0 0 0 0\n";
    v1_sys_proc_t pr;
    assert(v1_sys_parse_stat(sample, 4, &pr) == 0);
    assert(pr.pid == 4242);
    assert(strcmp(pr.name, "my (odd) proc") == 0);
    assert(pr.state == 'S');
    assert(pr.rss_kb == 1500ULL * 4ULL);

    /* A kernel thread with no RSS. */
    static const char kthread[] =
        "2 (kthreadd) S 0 0 0 0 -1 2129984 0 0 0 0 0 0 0 0 20 0 1 0 1 0 0 0 0\n";
    assert(v1_sys_parse_stat(kthread, 4, &pr) == 0);
    assert(pr.rss_kb == 0ULL);

    assert(v1_sys_parse_stat("garbage", 4, &pr) == -1);
}

static void test_format(void)
{
    char b[32];
    v1_sys_format_kb(512, b, sizeof b);
    assert(strcmp(b, "512 KB") == 0);
    v1_sys_format_kb(3072, b, sizeof b);
    assert(strcmp(b, "3.0 MB") == 0);
    v1_sys_format_kb(2ULL * 1024 * 1024, b, sizeof b);
    assert(strcmp(b, "2.0 GB") == 0);
}

static void test_supply(void)
{
    static const char batt[] =
        "POWER_SUPPLY_NAME=battery\n"
        "POWER_SUPPLY_TYPE=Battery\n"
        "POWER_SUPPLY_STATUS=Charging\n"
        "POWER_SUPPLY_HEALTH=Good\n"
        "POWER_SUPPLY_PRESENT=1\n"
        "POWER_SUPPLY_TECHNOLOGY=Li-ion\n"
        "POWER_SUPPLY_CAPACITY=78\n"
        "POWER_SUPPLY_VOLTAGE_NOW=4023000\n"
        "POWER_SUPPLY_CURRENT_NOW=-310000\n"
        "POWER_SUPPLY_TEMP=315\n"
        "SOMETHING_ELSE=1\n";
    v1_sys_supply_t p;
    assert(v1_sys_parse_supply(batt, &p) == 10);
    assert(strcmp(p.name, "battery") == 0 && strcmp(p.type, "Battery") == 0);
    assert(strcmp(p.status, "Charging") == 0 && strcmp(p.technology, "Li-ion") == 0);
    assert(p.present == 1 && p.online == V1_SYS_NA);
    assert(p.capacity == 78 && p.voltage_uv == 4023000);
    assert(p.current_ua == -310000 && p.temp_dc == 315);

    char st[48], ms[64];
    v1_sys_supply_lines(&p, st, sizeof st, ms, sizeof ms);
    assert(strcmp(st, "Charging \xC2\xB7 78%") == 0);
    assert(strcmp(ms, "4.02 V \xC2\xB7 -310 mA \xC2\xB7 31.5 C") == 0);

    /* A cable: online flag only, nothing measured. */
    assert(v1_sys_parse_supply("POWER_SUPPLY_NAME=usb\nPOWER_SUPPLY_TYPE=USB\nPOWER_SUPPLY_ONLINE=0\n", &p) == 3);
    v1_sys_supply_lines(&p, st, sizeof st, ms, sizeof ms);
    assert(strcmp(st, "Offline") == 0);
    assert(strcmp(ms, "no measurements") == 0);

    /* A bad health shows; a sub-zero temperature keeps its sign. */
    assert(v1_sys_parse_supply("POWER_SUPPLY_HEALTH=Overheat\nPOWER_SUPPLY_TEMP=-25\nPOWER_SUPPLY_CAPACITY=5\n", &p) == 3);
    v1_sys_supply_lines(&p, st, sizeof st, ms, sizeof ms);
    assert(strcmp(st, "State unknown \xC2\xB7 5% \xC2\xB7 Overheat") == 0);
    assert(strcmp(ms, "-2.5 C") == 0);

    /* Junk and non-numbers are ignored, not guessed. */
    assert(v1_sys_parse_supply("", &p) == 0);
    assert(v1_sys_parse_supply("POWER_SUPPLY_CAPACITY=abc\nno equals sign\n", &p) == 0);
    assert(p.capacity == V1_SYS_NA);
}

static void test_refresh_is_safe(void)
{
    /* On Linux this reads /proc; on macOS the reads fail and fields stay
     * zero. Either way it must not crash and must keep the busiest first. */
    v1_sysinfo_t s;
    memset(&s, 0, sizeof s);
    v1_sysinfo_refresh(&s);
    for (int i = 1; i < s.n_procs; i++)
        assert(s.procs[i - 1].rss_kb >= s.procs[i].rss_kb);
    assert(s.n_procs <= V1_SYS_MAX_PROCS);
    assert(s.n_mounts <= V1_SYS_MAX_MOUNTS);
    assert(s.n_supplies <= V1_SYS_MAX_SUPPLIES);
}

static void test_cpu(void)
{
    unsigned long long busy, total;
    assert(v1_sys_parse_cpu("cpu  10 1 20 300 40 5 6 7 0 0\ncpu0 1 2 3 4\n", &busy, &total) == 0);
    assert(total == 389 && busy == 49);
    assert(v1_sys_parse_cpu("cpu 1 2", &busy, &total) == -1);
    assert(v1_sys_parse_cpu("", &busy, &total) == -1);
}

int main(void)
{
    test_uptime_loadavg();
    test_meminfo();
    test_cpuinfo();
    test_cpu();
    test_mounts();
    test_proc_stat();
    test_format();
    test_supply();
    test_refresh_is_safe();
    printf("PASS test_sysinfo\n");
    return 0;
}
