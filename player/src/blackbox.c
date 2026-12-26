#include "blackbox.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void bb_init(blackbox_t *bb)
{
    if (!bb)
        return;
    memset(bb, 0, sizeof *bb);
    bb->max_temp_dc = BB_NA_TEMP;
}

void bb_record_boot(blackbox_t *bb, unsigned boot_ms, long unix_ts)
{
    if (!bb)
        return;
    bb->boot_ms = boot_ms;
    char msg[64];
    snprintf(msg, sizeof msg, "Player ready in %u.%02u s",
             boot_ms / 1000u, (boot_ms % 1000u) / 10u);
    bb_log_event(bb, BB_EV_BOOT, (long)boot_ms, unix_ts, msg);
}

static void clean_line(char *dst, size_t cap, const char *src)
{
    size_t j = 0;
    if (!src || cap == 0) {
        if (cap > 0)
            dst[0] = '\0';
        return;
    }
    for (size_t i = 0; src[i] && j + 1 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '\r' || c == '\n')
            break;
        dst[j++] = (c < 0x20 || c == '\t') ? ' ' : (char)c;
    }
    dst[j] = '\0';
}

void bb_log_event(blackbox_t *bb, bb_ev_kind_t kind, long now_ms,
                  long unix_ts, const char *text)
{
    if (!bb)
        return;
    bb_event_t *e = &bb->events[bb->ev_head];
    memset(e, 0, sizeof *e);
    e->at_ms = now_ms;
    e->unix_ts = unix_ts;
    e->kind = kind;
    clean_line(e->text, sizeof e->text, text ? text : "");
    bb->ev_head = (bb->ev_head + 1) % BB_MAX_EVENTS;
    if (bb->ev_count < BB_MAX_EVENTS)
        bb->ev_count++;

    switch (kind) {
    case BB_EV_WIFI:  bb->wifi_count++; break;
    case BB_EV_BT:    bb->bt_count++; break;
    case BB_EV_USB:   bb->usb_count++; break;
    case BB_EV_AUDIO: bb->audio_count++; break;
    case BB_EV_CRASH: bb->crash_count++; break;
    default: break;
    }
}

static void extract_battery(const v1_sysinfo_t *sys, int *pct, int *mv,
                            int *temp_dc, int *charging)
{
    *pct = -1;
    *mv = 0;
    *temp_dc = BB_NA_TEMP;
    *charging = 0;
    if (!sys)
        return;
    for (int i = 0; i < sys->n_supplies; i++) {
        const v1_sys_supply_t *sp = &sys->supplies[i];
        /* The V1's kernel gives no type; only a battery has a capacity. */
        if (strcmp(sp->type, "Battery") != 0 && sp->capacity == V1_SYS_NA) {
            if (sp->online == 1)
                *charging = 1;
            continue;
        }
        if (sp->temp_dc != V1_SYS_NA)
            *temp_dc = sp->temp_dc;
        /* The V1's axp_battery: 0 %, 0 V, "Charging". Only its temperature is real. */
        if (sp->capacity == 0 && sp->voltage_uv == 0)
            continue;
        if (sp->capacity >= 0 && sp->capacity <= 100)
            *pct = sp->capacity;
        if (sp->voltage_uv != V1_SYS_NA && sp->voltage_uv > 0)
            *mv = sp->voltage_uv / 1000;
        if (strcmp(sp->status, "Charging") == 0 || strcmp(sp->status, "Full") == 0)
            *charging = 1;
    }
}

static int compute_cpu_pct(const v1_sysinfo_t *sys, int override_pct)
{
    if (override_pct >= 0)
        return override_pct > 100 ? 100 : override_pct;
    if (!sys)
        return 0;
    int ncpu = sys->ncpus > 0 ? sys->ncpus : 1;
    unsigned pct = sys->load_x100[0] / (unsigned)ncpu;
    return pct > 100u ? 100 : (int)pct;
}

static int compute_mem_pct(const v1_sysinfo_t *sys)
{
    if (!sys || sys->mem_total_kb == 0)
        return 0;
    unsigned long long free_kb = sys->mem_avail_kb > 0 ? sys->mem_avail_kb : sys->mem_free_kb;
    if (free_kb >= sys->mem_total_kb)
        return 0;
    unsigned long long used = sys->mem_total_kb - free_kb;
    int pct = (int)((used * 100ULL) / sys->mem_total_kb);
    return pct > 100 ? 100 : pct;
}

void bb_sample_sysinfo(blackbox_t *bb, long now_ms, long unix_ts,
                       const v1_sysinfo_t *sys, int cpu_pct_override)
{
    if (!bb)
        return;
    int cpu = compute_cpu_pct(sys, cpu_pct_override);
    int mem = compute_mem_pct(sys);
    int bpct, bmv, btemp, chg;
    extract_battery(sys, &bpct, &bmv, &btemp, &chg);

    bb_sample_t *s = &bb->hist[bb->hist_head];
    s->at_ms = now_ms;
    s->unix_ts = unix_ts;
    s->cpu_pct = (uint8_t)cpu;
    s->mem_pct = (uint8_t)mem;
    s->batt_pct = (int8_t)bpct;
    s->batt_mv = (uint16_t)(bmv > 0 && bmv < 65535 ? bmv : 0);
    s->temp_dc = (int16_t)(btemp == BB_NA_TEMP ? BB_NA_TEMP : btemp);

    bb->hist_head = (bb->hist_head + 1) % BB_HIST_LEN;
    if (bb->hist_count < BB_HIST_LEN)
        bb->hist_count++;

    if (s->cpu_pct > bb->peak_cpu)
        bb->peak_cpu = s->cpu_pct;
    if (s->mem_pct > bb->peak_mem)
        bb->peak_mem = s->mem_pct;
    if (s->batt_mv > 0) {
        if (bb->min_mv == 0 || s->batt_mv < bb->min_mv)
            bb->min_mv = s->batt_mv;
        if (s->batt_mv > bb->max_mv)
            bb->max_mv = s->batt_mv;
    }
    if (s->temp_dc != BB_NA_TEMP &&
        (bb->max_temp_dc == BB_NA_TEMP || s->temp_dc > bb->max_temp_dc)) {
        bb->max_temp_dc = s->temp_dc;
    }
}

/* "2026-12-26 07:00:00 text": the time, and *text moved on to what follows it. */
static long line_time(const char **text)
{
    struct tm tm;
    int n = 0;
    memset(&tm, 0, sizeof tm);
    if (sscanf(*text, "%4d-%2d-%2d %2d:%2d:%2d %n", &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
               &tm.tm_hour, &tm.tm_min, &tm.tm_sec, &n) != 6 || n == 0)
        return 0;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    time_t t = mktime(&tm);
    *text += n;
    return t == (time_t)-1 ? 0 : (long)t;
}

int bb_ingest_faults(blackbox_t *bb, const char *faults_path,
                     long now_ms, long unix_ts)
{
    if (!bb || !faults_path || !faults_path[0])
        return 0;
    FILE *fp = fopen(faults_path, "r");
    if (!fp)
        return 0;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return 0;
    }
    long end = ftell(fp);
    if (end < 0) {
        fclose(fp);
        return 0;
    }
    if (end < bb->fault_offset)
        bb->fault_offset = 0; /* rotated */
    if (fseek(fp, bb->fault_offset, SEEK_SET) != 0) {
        fclose(fp);
        return 0;
    }
    int added = 0;
    long before = unix_ts;
    char line[192];
    while (fgets(line, sizeof line, fp)) {
        size_t len = strlen(line);
        if (line[len - 1] != '\n' && len < sizeof line - 1)
            break;                 /* still being written: next time */
        bb->fault_offset += (long)len;
        const char *text = line;
        long ts = line_time(&text);
        if (ts)
            before = ts;
        if (strncmp(text, "crash:", 6) == 0)
            bb_log_event(bb, BB_EV_CRASH, now_ms, bb->fault_offset >= end ? unix_ts : before, text);
        else if (strncmp(text, "sound:", 6) == 0)
            bb_log_event(bb, BB_EV_AUDIO, now_ms, before, text);
        else
            continue;              /* "output: 24-bit at ...": no fault */
        added++;
    }
    fclose(fp);
    return added;
}

int bb_get_samples(const blackbox_t *bb, bb_sample_t *out, int max_out)
{
    if (!bb || !out || max_out <= 0)
        return 0;
    int n = bb->hist_count < max_out ? bb->hist_count : max_out;
    int start = (bb->hist_head - n + BB_HIST_LEN) % BB_HIST_LEN;
    for (int i = 0; i < n; i++)
        out[i] = bb->hist[(start + i) % BB_HIST_LEN];
    return n;
}

int bb_get_events(const blackbox_t *bb, bb_event_t *out, int max_out)
{
    if (!bb || !out || max_out <= 0)
        return 0;
    int n = bb->ev_count < max_out ? bb->ev_count : max_out;
    for (int i = 0; i < n; i++) {
        int idx = (bb->ev_head - 1 - i + BB_MAX_EVENTS) % BB_MAX_EVENTS;
        out[i] = bb->events[idx];
    }
    return n;
}

void bb_observatory(const blackbox_t *bb, const v1_sysinfo_t *sys,
                    int wifi_on, int bt_on, int usb_on, unsigned fact_idx,
                    bb_observatory_t *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->temp_dc = BB_NA_TEMP;
    out->wifi_on = wifi_on != 0;
    out->bt_on = bt_on != 0;
    out->usb_on = usb_on != 0;

    if (sys) {
        out->uptime_s = sys->uptime_s;
        out->cpu_pct = compute_cpu_pct(sys, -1);
        out->mem_pct = compute_mem_pct(sys);
        extract_battery(sys, &out->batt_pct, &out->batt_mv, &out->temp_dc, &out->charging);
    }
    if (bb) {
        out->boot_ms = bb->boot_ms;
        out->wifi_events = bb->wifi_count;
        out->bt_events = bb->bt_count;
        out->usb_events = bb->usb_count;
        out->crash_count = bb->crash_count;
        const bb_sample_t *last = &bb->hist[(bb->hist_head - 1 + BB_HIST_LEN) % BB_HIST_LEN];
        if (bb->hist_count > 0)
            out->cpu_pct = last->cpu_pct;   /* measured; the load is only a guess */
        if (!sys && bb->hist_count > 0) {
            out->mem_pct = last->mem_pct;
            out->batt_pct = last->batt_pct;
            out->batt_mv = last->batt_mv;
            out->temp_dc = last->temp_dc;
        }
    }

    switch (fact_idx % 5u) {
    case 0:
        if (bb && bb->boot_ms > 0)
            snprintf(out->fact, sizeof out->fact, "Cold boot took %u.%02u s (%u crashes recorded)",
                     bb->boot_ms / 1000u, (bb->boot_ms % 1000u) / 10u, bb->crash_count);
        else
            snprintf(out->fact, sizeof out->fact, "Uptime %llu min · %d%% RAM in use",
                     out->uptime_s / 60ULL, out->mem_pct);
        break;
    case 1:
        if (bb && bb->max_mv > 0)
            snprintf(out->fact, sizeof out->fact, "Battery rail span: %u.%02u V .. %u.%02u V",
                     bb->min_mv / 1000u, (bb->min_mv % 1000u) / 10u,
                     bb->max_mv / 1000u, (bb->max_mv % 1000u) / 10u);
        else
            snprintf(out->fact, sizeof out->fact, "Battery state: %s",
                     out->charging ? "Charging" : "On cell");
        break;
    case 2:
        if (bb)
            snprintf(out->fact, sizeof out->fact, "Peak load %u%% CPU · Peak memory %u%%",
                     (unsigned)bb->peak_cpu, (unsigned)bb->peak_mem);
        else
            snprintf(out->fact, sizeof out->fact, "Load %d%% CPU · Memory %d%%",
                     out->cpu_pct, out->mem_pct);
        break;
    case 3:
        snprintf(out->fact, sizeof out->fact, "Events: %u Wi-Fi · %u BT · %u USB",
                 out->wifi_events, out->bt_events, out->usb_events);
        break;
    default:
        if (out->temp_dc != BB_NA_TEMP)
            snprintf(out->fact, sizeof out->fact, "PMIC die temperature %d.%d C",
                     out->temp_dc / 10, abs(out->temp_dc % 10));
        else
            snprintf(out->fact, sizeof out->fact, "Radios: Wi-Fi %s · BT %s · USB %s",
                     out->wifi_on ? "ON" : "off", out->bt_on ? "ON" : "off",
                     out->usb_on ? "ON" : "off");
        break;
    }
}

const char *bb_event_kind_label(bb_ev_kind_t k)
{
    switch (k) {
    case BB_EV_BOOT:  return "BOOT";
    case BB_EV_WIFI:  return "WIFI";
    case BB_EV_BT:    return "BT";
    case BB_EV_USB:   return "USB";
    case BB_EV_AUDIO: return "AUDIO";
    case BB_EV_POWER: return "POWER";
    case BB_EV_CRASH: return "CRASH";
    default:          return "SYS";
    }
}

int bb_save(const blackbox_t *bb, const char *path)
{
    if (!bb || !path || !path[0])
        return -1;
    char tmp[512];
    int n = snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (n < 0 || (size_t)n >= sizeof tmp)
        return -1;
    FILE *fp = fopen(tmp, "w");
    if (!fp)
        return -1;
    fprintf(fp, "BBOX1\t%u\t%u\t%u\t%u\t%u\t%u\t%ld\t%u\t%u\t%u\t%u\t%d\n",
            bb->boot_ms, bb->wifi_count, bb->bt_count, bb->usb_count,
            bb->audio_count, bb->crash_count, bb->fault_offset,
            (unsigned)bb->peak_cpu, (unsigned)bb->peak_mem,
            (unsigned)bb->min_mv, (unsigned)bb->max_mv, (int)bb->max_temp_dc);

    bb_sample_t samples[BB_HIST_LEN];
    int ns = bb_get_samples(bb, samples, BB_HIST_LEN);
    for (int i = 0; i < ns; i++) {
        fprintf(fp, "S\t%ld\t%ld\t%u\t%u\t%d\t%u\t%d\n",
                samples[i].at_ms, samples[i].unix_ts, (unsigned)samples[i].cpu_pct,
                (unsigned)samples[i].mem_pct, (int)samples[i].batt_pct,
                (unsigned)samples[i].batt_mv, (int)samples[i].temp_dc);
    }

    int ev_start = (bb->ev_head - bb->ev_count + BB_MAX_EVENTS) % BB_MAX_EVENTS;
    for (int i = 0; i < bb->ev_count; i++) {
        const bb_event_t *e = &bb->events[(ev_start + i) % BB_MAX_EVENTS];
        fprintf(fp, "E\t%d\t%ld\t%ld\t%s\n",
                (int)e->kind, e->at_ms, e->unix_ts, e->text);
    }

    int bad = ferror(fp);
    if (fclose(fp) != 0 || bad) {
        remove(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

int bb_load(blackbox_t *bb, const char *path)
{
    if (!bb || !path)
        return -1;
    bb_init(bb);
    FILE *fp = fopen(path, "r");
    if (!fp)
        return -1;
    char line[256];
    if (!fgets(line, sizeof line, fp) || strncmp(line, "BBOX1\t", 6) != 0) {
        fclose(fp);
        return -1;
    }
    unsigned pcpu = 0, pmem = 0, minmv = 0, maxmv = 0;
    int maxt = BB_NA_TEMP;
    if (sscanf(line + 6, "%u\t%u\t%u\t%u\t%u\t%u\t%ld\t%u\t%u\t%u\t%u\t%d",
               &bb->boot_ms, &bb->wifi_count, &bb->bt_count, &bb->usb_count,
               &bb->audio_count, &bb->crash_count, &bb->fault_offset,
               &pcpu, &pmem, &minmv, &maxmv, &maxt) < 7) {
        fclose(fp);
        return -1;
    }
    bb->peak_cpu = (uint8_t)pcpu;
    bb->peak_mem = (uint8_t)pmem;
    bb->min_mv = (uint16_t)minmv;
    bb->max_mv = (uint16_t)maxmv;
    bb->max_temp_dc = (int16_t)maxt;

    while (fgets(line, sizeof line, fp)) {
        if (line[0] == 'S' && line[1] == '\t') {
            long at = 0, uts = 0;
            unsigned cpu = 0, mem = 0, mv = 0;
            int bp = -1, td = BB_NA_TEMP;
            if (sscanf(line + 2, "%ld\t%ld\t%u\t%u\t%d\t%u\t%d",
                       &at, &uts, &cpu, &mem, &bp, &mv, &td) == 7) {
                bb_sample_t *s = &bb->hist[bb->hist_head];
                s->at_ms = at;
                s->unix_ts = uts;
                s->cpu_pct = (uint8_t)cpu;
                s->mem_pct = (uint8_t)mem;
                s->batt_pct = (int8_t)bp;
                s->batt_mv = (uint16_t)mv;
                s->temp_dc = (int16_t)td;
                bb->hist_head = (bb->hist_head + 1) % BB_HIST_LEN;
                if (bb->hist_count < BB_HIST_LEN)
                    bb->hist_count++;
            }
        } else if (line[0] == 'E' && line[1] == '\t') {
            int kind = 0;
            long at = 0, uts = 0;
            char txt[64];
            txt[0] = '\0';
            if (sscanf(line + 2, "%d\t%ld\t%ld\t%63[^\r\n]", &kind, &at, &uts, txt) >= 3) {
                bb_event_t *e = &bb->events[bb->ev_head];
                e->kind = (bb_ev_kind_t)kind;
                e->at_ms = at;
                e->unix_ts = uts;
                clean_line(e->text, sizeof e->text, txt);
                bb->ev_head = (bb->ev_head + 1) % BB_MAX_EVENTS;
                if (bb->ev_count < BB_MAX_EVENTS)
                    bb->ev_count++;
            }
        }
    }
    fclose(fp);
    return 0;
}

void bb_json_str(FILE *fp, const char *s)
{
    fputc('"', fp);
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            fputc('\\', fp);
            fputc((char)c, fp);
        } else if (c >= 0x20) {
            fputc((char)c, fp);
        }
    }
    fputc('"', fp);
}

int bb_export_json(const blackbox_t *bb, const char *path)
{
    if (!bb || !path || !path[0])
        return -1;
    FILE *fp = fopen(path, "w");
    if (!fp)
        return -1;
    fprintf(fp, "{\n  \"boot_ms\": %u,\n  \"crashes\": %u,\n  \"wifi_events\": %u,\n"
                "  \"bt_events\": %u,\n  \"usb_events\": %u,\n  \"peak_cpu\": %u,\n"
                "  \"peak_mem\": %u,\n  \"events\": [\n",
            bb->boot_ms, bb->crash_count, bb->wifi_count,
            bb->bt_count, bb->usb_count, (unsigned)bb->peak_cpu, (unsigned)bb->peak_mem);
    bb_event_t evs[BB_MAX_EVENTS];
    int ne = bb_get_events(bb, evs, BB_MAX_EVENTS);
    for (int i = 0; i < ne; i++) {
        fprintf(fp, "    {\"kind\": \"%s\", \"at_ms\": %ld, \"ts\": %ld, \"text\": ",
                bb_event_kind_label(evs[i].kind), evs[i].at_ms, evs[i].unix_ts);
        bb_json_str(fp, evs[i].text);
        fprintf(fp, "}%s\n", i + 1 < ne ? "," : "");
    }
    fprintf(fp, "  ],\n  \"samples\": [\n");
    bb_sample_t sm[BB_HIST_LEN];
    int ns = bb_get_samples(bb, sm, BB_HIST_LEN);
    for (int i = 0; i < ns; i++) {
        fprintf(fp, "    {\"ts\": %ld, \"cpu\": %u, \"mem\": %u", sm[i].unix_ts,
                (unsigned)sm[i].cpu_pct, (unsigned)sm[i].mem_pct);
        if (sm[i].batt_pct >= 0)
            fprintf(fp, ", \"batt\": %d", (int)sm[i].batt_pct);
        if (sm[i].batt_mv)
            fprintf(fp, ", \"mv\": %u", (unsigned)sm[i].batt_mv);
        if (sm[i].temp_dc != BB_NA_TEMP)
            fprintf(fp, ", \"temp_dc\": %d", (int)sm[i].temp_dc);
        fprintf(fp, "}%s\n", i + 1 < ns ? "," : "");
    }
    fprintf(fp, "  ]\n}\n");
    return fclose(fp) == 0 ? 0 : -1;
}
