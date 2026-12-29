/* USB cable, ADB and card-write state, read from sysfs, configfs and /proc
 * (usbplug.h). */
#include "usbplug.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

up_host_t usbplug_host_from_state(const char *state)
{
    static const struct { const char *s; up_host_t h; } map[] = {
        {"not attached", UP_HOST_NONE},   {"attached", UP_HOST_NONE},
        {"powered", UP_HOST_NONE},        {"default", UP_HOST_ENUM},
        {"addressed", UP_HOST_ENUM},      {"reconnecting", UP_HOST_ENUM},
        {"unauthenticated", UP_HOST_ENUM}, {"configured", UP_HOST_CONFIGURED},
        {"suspended", UP_HOST_SUSPENDED},
    };
    if (!state)
        return UP_HOST_UNKNOWN;
    size_t n = strlen(state);
    while (n && (state[n - 1] == '\n' || state[n - 1] == ' ' || state[n - 1] == '\r'))
        n--;
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (strlen(map[i].s) == n && strncmp(map[i].s, state, n) == 0)
            return map[i].h;
    return UP_HOST_UNKNOWN;
}

int usbplug_parse_blkstat(const char *line, unsigned long long *rd, unsigned long long *wr)
{
    unsigned long long f[7];
    const char *p = line;
    if (!p)
        return -1;
    for (int i = 0; i < 7; i++) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!isdigit((unsigned char)*p))
            return -1;
        char *end;
        f[i] = strtoull(p, &end, 10);
        p = end;
    }
    if (rd)
        *rd = f[2];
    if (wr)
        *wr = f[6];
    return 0;
}

int usbplug_parse_procstat(const char *line, int *pid, char *comm, size_t ccap, int *ppid)
{
    if (!line)
        return -1;
    const char *lp = strchr(line, '(');
    const char *rp = strrchr(line, ')');
    if (!lp || !rp || rp < lp)
        return -1;
    char *end;
    long v = strtol(line, &end, 10);
    if (end == line || v <= 0)
        return -1;
    const char *p = rp + 1;
    while (*p == ' ')
        p++;
    if (!*p || p[1] != ' ')         /* the one-letter state */
        return -1;
    p += 2;
    long pp = strtol(p, &end, 10);
    if (end == p || pp < 0)
        return -1;
    if (pid)
        *pid = (int)v;
    if (ppid)
        *ppid = (int)pp;
    if (comm && ccap) {
        size_t n = (size_t)(rp - lp - 1);
        if (n >= ccap)
            n = ccap - 1;
        memcpy(comm, lp + 1, n);
        comm[n] = '\0';
    }
    return 0;
}

unsigned usbplug_rate_kbs(unsigned long long prev, unsigned long long cur, long dt_ms)
{
    if (dt_ms <= 0 || cur < prev)
        return 0;
    /* sectors * 512 B / 1024 = KB; per dt_ms ms -> * 1000 / dt_ms */
    unsigned long long kbs = (cur - prev) * 500ULL / (unsigned long long)dt_ms;
    return kbs > 0xFFFFFFFFULL ? 0xFFFFFFFFu : (unsigned)kbs;
}

void usbplug_fmt_size(unsigned long long sectors, char *out, size_t cap)
{
    unsigned long long kb = sectors / 2;
    if (kb < 1024)
        snprintf(out, cap, "%llu KB", kb);
    else if (kb < 1024ULL * 1024)
        snprintf(out, cap, "%llu.%llu MB", kb / 1024, (kb % 1024) * 10 / 1024);
    else
        snprintf(out, cap, "%llu.%llu GB", kb / (1024 * 1024),
                 (kb % (1024 * 1024)) * 10 / (1024 * 1024));
}

void usbplug_fmt_rate(unsigned kbs, char *out, size_t cap)
{
    if (kbs < 1024)
        snprintf(out, cap, "%u KB/s", kbs);
    else
        snprintf(out, cap, "%u.%u MB/s", kbs / 1024, (kbs % 1024) * 10 / 1024);
}

const char *usbplug_host_text(const usbplug_sample_t *s)
{
    if (s->adb_shells > 0)
        return "COMPUTER, WITH A SHELL OPEN";
    switch (s->host) {
    case UP_HOST_CONFIGURED: return "COMPUTER CONNECTED";
    case UP_HOST_ENUM: return "COMPUTER, CONNECTING";
    case UP_HOST_SUSPENDED: return "COMPUTER ASLEEP";
    case UP_HOST_NONE: return "NO COMPUTER, MAYBE A CHARGER";
    default: return "THE CABLE IS IN";
    }
}

/* First line of root+rel into buf; 0 when read. */
static int read_line(const char *root, const char *rel, char *buf, size_t cap)
{
    char path[512];
    snprintf(path, sizeof path, "%s%s", root, rel);
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    if (!fgets(buf, (int)cap, f))
        buf[0] = '\0';
    fclose(f);
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
        buf[--n] = '\0';
    return 0;
}

static void sample_udc(const char *root, usbplug_sample_t *s)
{
    char path[512];
    snprintf(path, sizeof path, "%s/sys/class/udc", root);
    DIR *d = opendir(path);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        char rel[320];
        snprintf(rel, sizeof rel, "/sys/class/udc/%s/state", e->d_name);
        if (read_line(root, rel, s->udc_state, sizeof s->udc_state) == 0) {
            s->udc_ok = 1;
            s->host = usbplug_host_from_state(s->udc_state);
        }
        break;   /* the V1 has one UDC (docs/recovery.md) */
    }
    closedir(d);
}

up_host_t usbplug_host(const char *root)
{
    usbplug_sample_t s;
    memset(&s, 0, sizeof s);
    s.host = UP_HOST_UNKNOWN;
    sample_udc(root, &s);
    return s.host;
}

static void sample_adb(const char *root, usbplug_sample_t *s)
{
    char path[512];
    snprintf(path, sizeof path, "%s/proc", root);
    DIR *d = opendir(path);
    if (!d)
        return;
    static int ppids[UP_MAX_PROCS];
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < UP_MAX_PROCS) {
        if (!isdigit((unsigned char)e->d_name[0]))
            continue;
        char rel[300], line[512], comm[32];
        snprintf(rel, sizeof rel, "/proc/%s/stat", e->d_name);
        int pid, ppid;
        if (read_line(root, rel, line, sizeof line) != 0 ||
            usbplug_parse_procstat(line, &pid, comm, sizeof comm, &ppid) != 0)
            continue;
        if (strcmp(comm, "adbd") == 0 && !s->adbd_pid)
            s->adbd_pid = pid;
        ppids[n++] = ppid;
    }
    closedir(d);
    if (s->adbd_pid)
        for (int i = 0; i < n; i++)
            if (ppids[i] == s->adbd_pid)
                s->adb_shells++;
}

void usbplug_sample(const char *root, usbplug_sample_t *s)
{
    memset(s, 0, sizeof *s);
    s->host = UP_HOST_UNKNOWN;
    s->gadget_bound = -1;
    if (!root)
        root = "";
    sample_udc(root, s);
    char b[64];
    if (read_line(root, "/sys/kernel/config/usb_gadget/adb_demo/UDC", b, sizeof b) == 0)
        s->gadget_bound = b[0] ? 1 : 0;
    sample_adb(root, s);
    char line[256];
    if (read_line(root, "/sys/block/mmcblk0/stat", line, sizeof line) == 0 &&
        usbplug_parse_blkstat(line, &s->sect_read, &s->sect_written) == 0)
        s->blk_ok = 1;
}
