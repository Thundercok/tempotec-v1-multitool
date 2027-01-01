#ifndef V1_SYSINFO_H
#define V1_SYSINFO_H

#include <limits.h>
#include <stddef.h>

/* System inspector: kernel, uptime, load, memory, mounts and the busiest
 * processes, read from /proc and statvfs. Read-only; no shell calls. */

#define V1_SYS_MAX_MOUNTS 12
#define V1_SYS_MAX_PROCS  32   /* the busiest by resident memory */
#define V1_SYS_MAX_SUPPLIES 4
#define V1_SYS_NA INT_MIN      /* a number the driver did not report */

/* One /sys/class/power_supply/<name>/uevent (battery, usb, ac). Text fields
 * are empty and numbers are V1_SYS_NA when the driver does not give them. */
typedef struct {
    char name[16];
    char type[16];         /* Battery, USB, Mains */
    char status[16];       /* Charging, Discharging, Full, Not charging */
    char health[16];
    char technology[16];
    int  present;          /* 0 / 1 */
    int  online;           /* 0 / 1 */
    int  capacity;         /* percent */
    int  voltage_uv;
    int  current_ua;       /* negative while discharging on most drivers */
    int  temp_dc;          /* tenths of a degree C */
} v1_sys_supply_t;

typedef struct {
    char               dev[32];
    char               mount[48];
    char               fstype[16];
    unsigned long long total_kb;
    unsigned long long free_kb;   /* available to non-root users */
    int                readonly;
} v1_sys_mount_t;

typedef struct {
    int                pid;
    char               name[24];
    char               state;     /* R, S, D, Z, T ... from /proc/<pid>/stat */
    unsigned long long rss_kb;
} v1_sys_proc_t;

typedef struct {
    char               kernel[80];   /* "Linux 4.4.94 mips" */
    char               cpu[64];
    int                ncpus;
    unsigned long long uptime_s;
    unsigned           load_x100[3];  /* 1, 5, 15 minute load * 100 */
    unsigned long long mem_total_kb;
    unsigned long long mem_free_kb;
    unsigned long long mem_avail_kb;
    unsigned long long buffers_kb;
    unsigned long long cached_kb;
    unsigned long long swap_total_kb;
    unsigned long long swap_free_kb;
    v1_sys_mount_t     mounts[V1_SYS_MAX_MOUNTS];
    int                n_mounts;
    v1_sys_proc_t      procs[V1_SYS_MAX_PROCS];   /* sorted, biggest RSS first */
    int                n_procs;
    int                n_procs_total;             /* all pids seen */
    v1_sys_supply_t    supplies[V1_SYS_MAX_SUPPLIES];
    int                n_supplies;
} v1_sysinfo_t;

/* Pure parsers for the /proc text formats. Each returns the number of values
 * found, or 0 / -1 when the text holds nothing usable. */
int v1_sys_parse_meminfo(const char *text, v1_sysinfo_t *out);
int v1_sys_parse_uptime(const char *text, unsigned long long *secs_out);
int v1_sys_parse_loadavg(const char *text, unsigned out_x100[3]);
/* First line of /proc/stat: ticks spent working and all ticks, since boot. 0 on success. */
int v1_sys_parse_cpu(const char *text, unsigned long long *busy, unsigned long long *total);
int v1_sys_parse_cpuinfo(const char *text, char model[64], int *ncpus_out);
int v1_sys_parse_mounts(const char *text, v1_sys_mount_t *out, int max_out);
int v1_sys_parse_stat(const char *text, unsigned long page_kb, v1_sys_proc_t *out);

/* Parses a power_supply uevent (POWER_SUPPLY_KEY=value lines). Returns the
 * number of known keys found; 0 means the text held nothing usable. */
int v1_sys_parse_supply(const char *text, v1_sys_supply_t *out);

/* Two display lines for one supply: the state ("Charging · 78%") and the
 * measurements ("4.02 V · 310 mA · 31.5 C"). Unknown parts are left out. */
void v1_sys_supply_lines(const v1_sys_supply_t *p, char *state, size_t scap,
                         char *meas, size_t mcap);

/* Reads every source on the device and fills s. Missing files leave their
 * fields at zero; nothing here fails hard. */
void v1_sysinfo_refresh(v1_sysinfo_t *s);
/* Only uptime, load, memory and battery: cheap enough to call often. */
void v1_sysinfo_quick(v1_sysinfo_t *s);

/* Human-readable size: "512 KB", "12.3 MB", "1.2 GB". */
void v1_sys_format_kb(unsigned long long kb, char *out, size_t cap);

/* Storage explorer: one directory level, read-only. Dot entries are skipped;
 * folders sort first, then names case-insensitively. Returns the number of
 * entries stored (at most max_out), or -1 when the folder cannot be opened.
 * The size is V1_SYS_LATER until v1_sys_entry_size() asks for it: on FAT each
 * stat searches the whole folder. */
#define V1_SYS_LATER (~0ULL)
typedef struct {
    char               name[256];
    int                is_dir;
    unsigned long long size_kb;   /* files only; 0 for folders */
} v1_sys_entry_t;

int v1_sys_list_dir(const char *path, v1_sys_entry_t *out, int max_out);
/* Grow a reusable listing as needed, up to max_out. The caller owns *out
 * and *capacity (initially NULL and 0) and must free *out. */
int v1_sys_list_dir_grow(const char *path, v1_sys_entry_t **out, int *capacity, int max_out);
/* The size of an entry of the folder `path`, kept in it. */
unsigned long long v1_sys_entry_size(const char *path, v1_sys_entry_t *e);

/* Free and total space of the filesystem holding path. 0 on success. */
int v1_sys_space(const char *path, unsigned long long *total_kb, unsigned long long *free_kb);

#endif
