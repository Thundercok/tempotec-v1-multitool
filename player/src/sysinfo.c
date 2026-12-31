#include "sysinfo.h"
#include "fold.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

#define SYS_READ_CAP 4096   /* meminfo, mounts and cpuinfo are a few KB */

/* Copies the next line of text into buf; returns 0 at the end of the text. */
static int next_line(const char **p, char *buf, size_t cap)
{
    if (!**p)
        return 0;
    size_t i = 0;
    while (**p && **p != '\n') {
        if (i + 1 < cap)
            buf[i++] = **p;
        (*p)++;
    }
    if (**p == '\n')
        (*p)++;
    buf[i] = '\0';
    return 1;
}

/* "Key:   123 kB" -> 123 when line starts with key. */
static int line_value(const char *line, const char *key, unsigned long long *out)
{
    size_t n = strlen(key);
    if (strncmp(line, key, n) != 0)
        return 0;
    const char *p = line + n;
    if (*p != ':')
        return 0;
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    char *end;
    unsigned long long v = strtoull(p, &end, 10);
    if (end == p)
        return 0;
    *out = v;
    return 1;
}

int v1_sys_parse_meminfo(const char *text, v1_sysinfo_t *out)
{
    int found = 0;
    const char *p = text;
    char line[96];
    unsigned long long v;
    while (next_line(&p, line, sizeof line)) {
        if (line_value(line, "MemTotal", &v)) { out->mem_total_kb = v; found++; }
        else if (line_value(line, "MemFree", &v)) { out->mem_free_kb = v; found++; }
        else if (line_value(line, "MemAvailable", &v)) { out->mem_avail_kb = v; found++; }
        else if (line_value(line, "Buffers", &v)) { out->buffers_kb = v; found++; }
        else if (line_value(line, "Cached", &v)) { out->cached_kb = v; found++; }
        else if (line_value(line, "SwapTotal", &v)) { out->swap_total_kb = v; found++; }
        else if (line_value(line, "SwapFree", &v)) { out->swap_free_kb = v; found++; }
    }
    return found;
}

int v1_sys_parse_uptime(const char *text, unsigned long long *secs_out)
{
    char *end;
    unsigned long long v = strtoull(text, &end, 10);
    if (end == text)
        return -1;
    *secs_out = v;
    return 0;
}

/* "0.52 0.48 0.40 1/97 1234" -> {52, 48, 40}. Two decimals, truncated. */
int v1_sys_parse_loadavg(const char *text, unsigned out_x100[3])
{
    const char *p = text;
    int n = 0;
    for (int i = 0; i < 3; i++) {
        while (*p == ' ')
            p++;
        if (!isdigit((unsigned char)*p))
            break;
        char *end;
        unsigned long whole = strtoul(p, &end, 10);
        unsigned long frac = 0;
        p = end;
        if (*p == '.') {
            p++;
            for (int d = 0; d < 2; d++) {
                frac *= 10;
                if (isdigit((unsigned char)*p)) {
                    frac += (unsigned long)(*p - '0');
                    p++;
                }
            }
            while (isdigit((unsigned char)*p))
                p++;
        }
        out_x100[i] = (unsigned)(whole * 100UL + frac);
        n++;
    }
    return n;
}

int v1_sys_parse_cpuinfo(const char *text, char model[64], int *ncpus_out)
{
    const char *p = text;
    char line[128];
    int procs = 0;
    int found = 0;
    model[0] = '\0';
    while (next_line(&p, line, sizeof line)) {
        if (strncmp(line, "processor", 9) == 0) {
            procs++;
            continue;
        }
        if (model[0] == '\0' &&
            (strncmp(line, "cpu model", 9) == 0 || strncmp(line, "model name", 10) == 0)) {
            const char *colon = strchr(line, ':');
            if (colon) {
                const char *v = colon + 1;
                while (*v == ' ' || *v == '\t')
                    v++;
                snprintf(model, 64, "%s", v);
                found++;
            }
        }
    }
    if (procs == 0 && found == 0)
        return 0;
    *ncpus_out = procs > 0 ? procs : 1;
    return found + procs;
}

static int is_virtual_fs(const char *fstype)
{
    static const char *const skip[] = {
        "proc", "sysfs", "devpts", "devtmpfs", "tmpfs", "cgroup", "debugfs",
        "configfs", "rootfs", "securityfs", "pstore", "mqueue", "ramfs",
        "fusectl", "binfmt_misc", "autofs", "hugetlbfs", "rpc_pipefs", NULL
    };
    for (int i = 0; skip[i]; i++) {
        if (strcmp(fstype, skip[i]) == 0)
            return 1;
    }
    return 0;
}

int v1_sys_parse_mounts(const char *text, v1_sys_mount_t *out, int max_out)
{
    const char *p = text;
    char line[256];
    int n = 0;
    while (n < max_out && next_line(&p, line, sizeof line)) {
        char dev[32], mount[48], fstype[16], opts[128];
        if (sscanf(line, "%31s %47s %15s %127s", dev, mount, fstype, opts) != 4)
            continue;
        if (is_virtual_fs(fstype))
            continue;
        v1_sys_mount_t *m = &out[n];
        memset(m, 0, sizeof *m);
        snprintf(m->dev, sizeof m->dev, "%s", dev);
        snprintf(m->mount, sizeof m->mount, "%s", mount);
        snprintf(m->fstype, sizeof m->fstype, "%s", fstype);
        /* "ro" must be a whole option, not part of "relatime" etc. */
        for (const char *o = opts; *o;) {
            size_t len = strcspn(o, ",");
            if (len == 2 && strncmp(o, "ro", 2) == 0)
                m->readonly = 1;
            o += len;
            if (*o == ',')
                o++;
        }
        n++;
    }
    return n;
}

int v1_sys_parse_stat(const char *text, unsigned long page_kb, v1_sys_proc_t *out)
{
    const char *lp = strchr(text, '(');
    const char *rp = strrchr(text, ')');
    if (!lp || !rp || rp < lp)
        return -1;

    char *end;
    long pid = strtol(text, &end, 10);
    if (end == text || pid < 0)
        return -1;

    size_t nl = (size_t)(rp - lp - 1);
    if (nl >= sizeof out->name)
        nl = sizeof out->name - 1;
    memcpy(out->name, lp + 1, nl);
    out->name[nl] = '\0';
    out->pid = (int)pid;

    /* Fields after ")": field 3 (state) is the first token; field 24 (rss,
     * in pages) is the 21st token after it. */
    const char *q = rp + 1;
    while (*q == ' ')
        q++;
    if (!*q)
        return -1;
    out->state = *q;
    for (int k = 0; k < 21; k++) {
        while (*q == ' ')
            q++;
        while (*q && *q != ' ' && *q != '\n')
            q++;
    }
    while (*q == ' ')
        q++;
    if (!isdigit((unsigned char)*q)) {
        out->rss_kb = 0;
        return 0;
    }
    out->rss_kb = strtoull(q, NULL, 10) * (unsigned long long)page_kb;
    return 0;
}

int v1_sys_parse_supply(const char *text, v1_sys_supply_t *out)
{
    memset(out, 0, sizeof *out);
    out->present = out->online = out->capacity = V1_SYS_NA;
    out->voltage_uv = out->current_ua = out->temp_dc = V1_SYS_NA;

    static const char pre[] = "POWER_SUPPLY_";
    const char *p = text;
    char line[96];
    int found = 0;
    while (next_line(&p, line, sizeof line)) {
        if (strncmp(line, pre, sizeof pre - 1) != 0)
            continue;
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        const char *key = line + sizeof pre - 1;
        const char *val = eq + 1;
        long num = strtol(val, NULL, 10);
        int is_num = (*val == '-' || isdigit((unsigned char)*val));
        if (strcmp(key, "NAME") == 0) snprintf(out->name, sizeof out->name, "%s", val);
        else if (strcmp(key, "TYPE") == 0) snprintf(out->type, sizeof out->type, "%s", val);
        else if (strcmp(key, "STATUS") == 0) snprintf(out->status, sizeof out->status, "%s", val);
        else if (strcmp(key, "HEALTH") == 0) snprintf(out->health, sizeof out->health, "%s", val);
        else if (strcmp(key, "TECHNOLOGY") == 0) snprintf(out->technology, sizeof out->technology, "%s", val);
        else if (is_num && strcmp(key, "PRESENT") == 0) out->present = num != 0;
        else if (is_num && strcmp(key, "ONLINE") == 0) out->online = num != 0;
        else if (is_num && strcmp(key, "CAPACITY") == 0) out->capacity = (int)num;
        else if (is_num && strcmp(key, "VOLTAGE_NOW") == 0) out->voltage_uv = (int)num;
        else if (is_num && strcmp(key, "CURRENT_NOW") == 0) out->current_ua = (int)num;
        else if (is_num && strcmp(key, "TEMP") == 0) out->temp_dc = (int)num;
        else
            continue;
        found++;
    }
    return found;
}

void v1_sys_supply_lines(const v1_sys_supply_t *p, char *state, size_t scap,
                         char *meas, size_t mcap)
{
    const char *st = p->status[0] ? p->status
                   : p->online == 1 ? "Online"
                   : p->online == 0 ? "Offline"
                   : p->present == 0 ? "Not present" : "State unknown";
    if (p->capacity != V1_SYS_NA)
        snprintf(state, scap, "%s \xC2\xB7 %d%%", st, p->capacity);
    else
        snprintf(state, scap, "%s", st);
    if (p->health[0] && strcmp(p->health, "Good") != 0) {
        size_t n = strlen(state);
        if (n < scap)
            snprintf(state + n, scap - n, " \xC2\xB7 %s", p->health);
    }

    meas[0] = '\0';
    size_t n = 0;
    char part[32];
    if (p->voltage_uv != V1_SYS_NA) {
        int mv = p->voltage_uv / 1000;
        snprintf(part, sizeof part, "%d.%02d V", mv / 1000, (mv % 1000) / 10);
        n += (size_t)snprintf(meas + n, mcap - n, "%s", part);
    }
    if (p->current_ua != V1_SYS_NA && n < mcap) {
        snprintf(part, sizeof part, "%d mA", p->current_ua / 1000);
        n += (size_t)snprintf(meas + n, mcap - n, "%s%s", n ? " \xC2\xB7 " : "", part);
    }
    if (p->temp_dc != V1_SYS_NA && n < mcap) {
        int t = p->temp_dc;
        snprintf(part, sizeof part, "%s%d.%d C", t < 0 ? "-" : "", abs(t) / 10, abs(t) % 10);
        n += (size_t)snprintf(meas + n, mcap - n, "%s%s", n ? " \xC2\xB7 " : "", part);
    }
    if (n == 0)
        snprintf(meas, mcap, "no measurements");
}

static int read_file(const char *path, char *buf, size_t cap)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = '\0';
    return (int)n;
}

static void add_proc(v1_sysinfo_t *s, const v1_sys_proc_t *pr)
{
    s->n_procs_total++;
    if (s->n_procs < V1_SYS_MAX_PROCS) {
        s->procs[s->n_procs++] = *pr;
        return;
    }
    /* Full: replace the smallest entry if this one is bigger. */
    int min = 0;
    for (int i = 1; i < s->n_procs; i++) {
        if (s->procs[i].rss_kb < s->procs[min].rss_kb)
            min = i;
    }
    if (pr->rss_kb > s->procs[min].rss_kb)
        s->procs[min] = *pr;
}

static void sort_procs(v1_sysinfo_t *s)
{
    for (int i = 1; i < s->n_procs; i++) {
        v1_sys_proc_t key = s->procs[i];
        int j = i - 1;
        while (j >= 0 && s->procs[j].rss_kb < key.rss_kb) {
            s->procs[j + 1] = s->procs[j];
            j--;
        }
        s->procs[j + 1] = key;
    }
}

int v1_sys_parse_cpu(const char *text, unsigned long long *busy, unsigned long long *total)
{
    /* user nice system idle iowait irq softirq steal */
    unsigned long long v[8] = {0}, sum = 0;
    int n = text ? sscanf(text, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2],
                          &v[3], &v[4], &v[5], &v[6], &v[7]) : 0;
    if (n < 4)
        return -1;
    for (int i = 0; i < 8; i++)
        sum += v[i];
    *total = sum;
    *busy = sum - v[3] - v[4];
    return 0;
}

void v1_sysinfo_quick(v1_sysinfo_t *s)
{
    char buf[SYS_READ_CAP];
    if (read_file("/proc/uptime", buf, sizeof buf) > 0)
        (void)v1_sys_parse_uptime(buf, &s->uptime_s);
    if (read_file("/proc/loadavg", buf, sizeof buf) > 0)
        (void)v1_sys_parse_loadavg(buf, s->load_x100);
    if (read_file("/proc/meminfo", buf, sizeof buf) > 0)
        (void)v1_sys_parse_meminfo(buf, s);

    s->n_supplies = 0;
    DIR *d = opendir("/sys/class/power_supply");
    if (d) {
        struct dirent *de;
        while (s->n_supplies < V1_SYS_MAX_SUPPLIES && (de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.')
                continue;
            char path[96];
            snprintf(path, sizeof path, "/sys/class/power_supply/%s/uevent", de->d_name);
            v1_sys_supply_t *sp = &s->supplies[s->n_supplies];
            if (read_file(path, buf, sizeof buf) > 0 && v1_sys_parse_supply(buf, sp) > 0) {
                if (!sp->name[0])
                    snprintf(sp->name, sizeof sp->name, "%s", de->d_name);
                s->n_supplies++;
            }
        }
        closedir(d);
    }
}

void v1_sysinfo_refresh(v1_sysinfo_t *s)
{
    char buf[SYS_READ_CAP];
    unsigned long page_kb = 4;
    long pg = sysconf(_SC_PAGESIZE);
    if (pg > 0)
        page_kb = (unsigned long)pg / 1024UL;
    if (page_kb == 0)
        page_kb = 1;

    struct utsname u;
    if (uname(&u) == 0)
        snprintf(s->kernel, sizeof s->kernel, "%s %s %s", u.sysname, u.release, u.machine);

    v1_sysinfo_quick(s);
    if (read_file("/proc/cpuinfo", buf, sizeof buf) > 0)
        (void)v1_sys_parse_cpuinfo(buf, s->cpu, &s->ncpus);

    s->n_mounts = 0;
    if (read_file("/proc/mounts", buf, sizeof buf) > 0)
        s->n_mounts = v1_sys_parse_mounts(buf, s->mounts, V1_SYS_MAX_MOUNTS);
    for (int i = 0; i < s->n_mounts; i++) {
        struct statvfs vfs;
        if (statvfs(s->mounts[i].mount, &vfs) == 0) {
            unsigned long long unit = vfs.f_frsize ? vfs.f_frsize : vfs.f_bsize;
            s->mounts[i].total_kb = (unsigned long long)vfs.f_blocks * unit / 1024ULL;
            s->mounts[i].free_kb = (unsigned long long)vfs.f_bavail * unit / 1024ULL;
        }
    }

    s->n_procs = 0;
    s->n_procs_total = 0;
    DIR *d = opendir("/proc");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (!isdigit((unsigned char)de->d_name[0]))
                continue;
            char path[64];
            snprintf(path, sizeof path, "/proc/%s/stat", de->d_name);
            v1_sys_proc_t pr;
            memset(&pr, 0, sizeof pr);
            if (read_file(path, buf, sizeof buf) > 0 &&
                v1_sys_parse_stat(buf, page_kb, &pr) == 0)
                add_proc(s, &pr);
        }
        closedir(d);
    }
    sort_procs(s);
}

void v1_sys_format_kb(unsigned long long kb, char *out, size_t cap)
{
    if (kb < 1024ULL)
        snprintf(out, cap, "%llu KB", kb);
    else if (kb < 1024ULL * 1024ULL)
        snprintf(out, cap, "%.1f MB", (double)kb / 1024.0);
    else
        snprintf(out, cap, "%.1f GB", (double)kb / (1024.0 * 1024.0));
}

/* Folders first, then names; case-insensitive within each group. */
static int entry_cmp(const void *pa, const void *pb)
{
    const v1_sys_entry_t *a = pa, *b = pb;
    if (a->is_dir != b->is_dir)
        return b->is_dir - a->is_dir;
    int c = fold_cmp(a->name, b->name);
    return c ? c : strcmp(a->name, b->name);
}

static int list_dir(const char *path, v1_sys_entry_t **out, int *capacity, int max_out, int grow)
{
    DIR *d = opendir(path);
    if (!d)
        return -1;
    int n = 0;
    struct dirent *de;
    while (n < max_out && (de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.')
            continue;
        if (n == *capacity) {
            if (!grow) break;
            int cap = *capacity ? (*capacity > max_out / 2 ? max_out : *capacity * 2) : 64;
            if (cap > max_out) cap = max_out;
            v1_sys_entry_t *p = realloc(*out, (size_t)cap * sizeof **out);
            if (!p) { closedir(d); return -1; }
            *out = p;
            *capacity = cap;
        }
        v1_sys_entry_t *e = &(*out)[n];
        snprintf(e->name, sizeof e->name, "%s", de->d_name);
        e->is_dir = de->d_type == DT_DIR;
        if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
            char full[1024];
            struct stat st;
            snprintf(full, sizeof full, "%s/%s", path, de->d_name);
            if (stat(full, &st) != 0)
                continue;
            e->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
        }
        e->size_kb = e->is_dir ? 0 : V1_SYS_LATER;
        n++;
    }
    closedir(d);
    if (n > 1) qsort(*out, (size_t)n, sizeof **out, entry_cmp);
    return n;
}

int v1_sys_list_dir(const char *path, v1_sys_entry_t *out, int max_out)
{
    int cap = max_out;
    return list_dir(path, &out, &cap, max_out, 0);
}

int v1_sys_list_dir_grow(const char *path, v1_sys_entry_t **out, int *capacity, int max_out)
{
    return list_dir(path, out, capacity, max_out, 1);
}

unsigned long long v1_sys_entry_size(const char *path, v1_sys_entry_t *e)
{
    if (e->size_kb == V1_SYS_LATER) {
        char full[1024];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, e->name);
        e->size_kb = stat(full, &st) == 0 ? (unsigned long long)st.st_size / 1024ULL : 0;
    }
    return e->size_kb;
}

int v1_sys_space(const char *path, unsigned long long *total_kb, unsigned long long *free_kb)
{
    struct statvfs vf;
    if (statvfs(path, &vf) != 0)
        return -1;
    unsigned long long unit = vf.f_frsize ? vf.f_frsize : vf.f_bsize;
    *total_kb = (unsigned long long)vf.f_blocks * unit / 1024ULL;
    *free_kb = (unsigned long long)vf.f_bavail * unit / 1024ULL;
    return 0;
}
