#include "fieldlog.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void clean_str(char *dst, size_t cap, const char *src)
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

static void safe_id(char *dst, size_t cap, const char *src)
{
    size_t j = 0;
    if (!src || !src[0])
        src = "session";
    for (size_t i = 0; src[i] && j + 1 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_') {
            dst[j++] = (char)c;
        } else if (c == ' ' || c == ':') {
            dst[j++] = '-';
        }
    }
    if (j == 0 && cap > 1)
        dst[j++] = 's';
    dst[j] = '\0';
}

void fl_session_start(fl_session_t *s, const char *id, const char *title,
                      const char *zone, long unix_ts)
{
    if (!s)
        return;
    memset(s, 0, sizeof *s);
    safe_id(s->id, sizeof s->id, id);
    clean_str(s->title, sizeof s->title, title && title[0] ? title : "Field Session");
    clean_str(s->zone, sizeof s->zone, zone && zone[0] ? zone : "Local");
    s->started_ts = unix_ts;
    s->updated_ts = unix_ts;
    s->peak_wifi_rssi = -127;
    s->peak_ble_rssi = -127;
}

static fl_entry_t *alloc_entry(fl_session_t *s, long unix_ts)
{
    if (!s || s->n_entries >= FL_MAX_ENTRIES)
        return NULL;
    fl_entry_t *e = &s->entries[s->n_entries++];
    memset(e, 0, sizeof *e);
    e->unix_ts = unix_ts;
    if (unix_ts > s->updated_ts)
        s->updated_ts = unix_ts;
    return e;
}

int fl_add_note(fl_session_t *s, long unix_ts, const char *note)
{
    if (!s || !note || !note[0])
        return -1;
    fl_entry_t *e = alloc_entry(s, unix_ts);
    if (!e)
        return -1;
    e->kind = FL_ENT_NOTE;
    clean_str(e->text, sizeof e->text, note);
    return 0;
}

int fl_add_signal(fl_session_t *s, long unix_ts, const char *label,
                  int rssi_dbm, int freq_mhz)
{
    if (!s)
        return -1;
    fl_entry_t *e = alloc_entry(s, unix_ts);
    if (!e)
        return -1;
    e->kind = FL_ENT_SIGNAL;
    clean_str(e->text, sizeof e->text, label && label[0] ? label : "Signal");
    e->rssi_dbm = rssi_dbm;
    e->freq_mhz = freq_mhz;
    return 0;
}

static int freq_ch(int freq)
{
    if (freq == 2484)
        return 14;
    if (freq >= 2412 && freq <= 2472)
        return (freq - 2407) / 5;
    if (freq >= 5180 && freq <= 5885)
        return (freq - 5000) / 5;
    return 0;
}

int fl_add_wifi_snapshot(fl_session_t *s, long unix_ts,
                         const wifi_ap_info_t *aps, int n_aps)
{
    if (!s || (n_aps > 0 && !aps))
        return -1;
    fl_entry_t *e = alloc_entry(s, unix_ts);
    if (!e)
        return -1;

    int keep = n_aps < FL_MAX_SNAP_APS ? n_aps : FL_MAX_SNAP_APS;
    if (keep < 0)
        keep = 0;
    s->n_last_wifi = keep;

    int open_n = 0, peak = -127;
    int ch_cnt[14];
    memset(ch_cnt, 0, sizeof ch_cnt);
    const char *top_ssid = "";

    for (int i = 0; i < n_aps; i++) {
        int ch = aps[i].channel > 0 ? aps[i].channel : freq_ch(aps[i].freq);
        if (strcmp(aps[i].sec, "OPEN") == 0)
            open_n++;
        if (ch >= 1 && ch <= 13)
            ch_cnt[ch]++;
        if (aps[i].rssi > peak) {
            peak = aps[i].rssi;
            top_ssid = aps[i].ssid[0] ? aps[i].ssid : "(hidden)";
        }
        if (i < keep) {
            fl_ap_rec_t *r = &s->last_wifi[i];
            memset(r, 0, sizeof *r);
            clean_str(r->ssid, sizeof r->ssid, aps[i].ssid);
            clean_str(r->bssid, sizeof r->bssid, aps[i].bssid);
            clean_str(r->sec, sizeof r->sec, aps[i].sec[0] ? aps[i].sec : "OPEN");
            r->channel = ch;
            r->rssi = aps[i].rssi;
        }
    }

    const int pri[3] = {1, 6, 11};
    int best = 1;
    for (int k = 1; k < 3; k++) {
        if (ch_cnt[pri[k]] < ch_cnt[best])
            best = pri[k];
    }

    if (n_aps > 0 && peak > s->peak_wifi_rssi)
        s->peak_wifi_rssi = peak;
    if (n_aps > s->total_wifi_seen)
        s->total_wifi_seen = n_aps;

    e->kind = FL_ENT_WIFI_SNAP;
    e->count = n_aps;
    e->open_count = open_n;
    e->best_ch = best;
    e->rssi_dbm = n_aps > 0 ? peak : 0;
    if (n_aps > 0)
        snprintf(e->text, sizeof e->text, "%d APs (%d open, top %.28s %d dBm)",
                 n_aps, open_n, top_ssid, peak);
    else
        snprintf(e->text, sizeof e->text, "0 APs heard");
    return 0;
}

int fl_add_ble_snapshot(fl_session_t *s, long unix_ts,
                        const ble_dev_t *devs, int n_devs)
{
    if (!s || (n_devs > 0 && !devs))
        return -1;
    fl_entry_t *e = alloc_entry(s, unix_ts);
    if (!e)
        return -1;

    int keep = n_devs < FL_MAX_SNAP_BLE ? n_devs : FL_MAX_SNAP_BLE;
    if (keep < 0)
        keep = 0;
    s->n_last_ble = keep;

    int peak = -127, tags = 0;
    for (int i = 0; i < n_devs; i++) {
        int dbm = ble_dbm(&devs[i]);
        if (dbm > peak)
            peak = dbm;
        if (ble_is_tag(devs[i].kind))
            tags++;
        if (i < keep) {
            fl_ble_rec_t *r = &s->last_ble[i];
            memset(r, 0, sizeof *r);
            /* Strict privacy: use ble_label() only, never raw 6-byte MAC. */
            char lbl[32];
            ble_label(&devs[i], lbl, sizeof lbl);
            clean_str(r->label, sizeof r->label, lbl);
            r->kind = devs[i].kind;
            r->rssi = (int8_t)(dbm < -127 ? -127 : dbm > 20 ? 20 : dbm);
            r->in_use = (uint8_t)(ble_in_use(devs[i].act) != 0);
        }
    }

    if (n_devs > 0 && peak > s->peak_ble_rssi)
        s->peak_ble_rssi = peak;
    if (n_devs > s->total_ble_seen)
        s->total_ble_seen = n_devs;

    e->kind = FL_ENT_BLE_SNAP;
    e->count = n_devs;
    e->open_count = tags;
    e->rssi_dbm = n_devs > 0 ? peak : 0;
    snprintf(e->text, sizeof e->text, "%d BLE nearby (%d tracker%s)",
             n_devs, tags, tags == 1 ? "" : "s");
    return 0;
}

const char *fl_entry_kind_label(fl_entry_kind_t k)
{
    switch (k) {
    case FL_ENT_NOTE:      return "NOTE";
    case FL_ENT_SIGNAL:    return "SIGNAL";
    case FL_ENT_WIFI_SNAP: return "WIFI";
    case FL_ENT_BLE_SNAP:  return "BLE";
    default:               return "ENTRY";
    }
}

int fl_save_session(const fl_session_t *s, const char *dir)
{
    if (!s || !dir || !dir[0] || !s->id[0])
        return -1;
    char path[512], tmp[520];
    int n = snprintf(path, sizeof path, "%s/%s.fls", dir, s->id);
    if (n < 0 || (size_t)n >= sizeof path)
        return -1;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);

    FILE *fp = fopen(tmp, "w");
    if (!fp)
        return -1;

    fprintf(fp, "FLOG1\t%s\t%ld\t%ld\t%d\t%d\t%d\t%d\t%s\t%s\n",
            s->id, s->started_ts, s->updated_ts,
            s->total_wifi_seen, s->total_ble_seen,
            s->peak_wifi_rssi, s->peak_ble_rssi,
            s->zone, s->title);

    for (int i = 0; i < s->n_entries; i++) {
        const fl_entry_t *e = &s->entries[i];
        fprintf(fp, "E\t%d\t%ld\t%d\t%d\t%d\t%d\t%d\t%s\n",
                (int)e->kind, e->unix_ts, e->rssi_dbm, e->freq_mhz,
                e->count, e->open_count, e->best_ch, e->text);
    }
    for (int i = 0; i < s->n_last_wifi; i++) {
        const fl_ap_rec_t *w = &s->last_wifi[i];
        fprintf(fp, "W\t%d\t%d\t%s\t%s\t%s\n",
                w->channel, w->rssi, w->sec, w->bssid, w->ssid);
    }
    for (int i = 0; i < s->n_last_ble; i++) {
        const fl_ble_rec_t *b = &s->last_ble[i];
        fprintf(fp, "B\t%u\t%d\t%u\t%s\n",
                (unsigned)b->kind, (int)b->rssi, (unsigned)b->in_use, b->label);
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

int fl_load_session(const char *path, fl_session_t *out)
{
    if (!path || !out)
        return -1;
    memset(out, 0, sizeof *out);
    FILE *fp = fopen(path, "r");
    if (!fp)
        return -1;

    char line[320];
    if (!fgets(line, sizeof line, fp) || strncmp(line, "FLOG1\t", 6) != 0) {
        fclose(fp);
        return -1;
    }
    if (sscanf(line + 6, "%23[^\t]\t%ld\t%ld\t%d\t%d\t%d\t%d\t%31[^\t]\t%47[^\r\n]",
               out->id, &out->started_ts, &out->updated_ts,
               &out->total_wifi_seen, &out->total_ble_seen,
               &out->peak_wifi_rssi, &out->peak_ble_rssi,
               out->zone, out->title) < 8) {
        fclose(fp);
        return -1;
    }

    while (fgets(line, sizeof line, fp)) {
        if (line[0] == 'E' && line[1] == '\t' && out->n_entries < FL_MAX_ENTRIES) {
            int k = 0;
            fl_entry_t *e = &out->entries[out->n_entries];
            memset(e, 0, sizeof *e);
            if (sscanf(line + 2, "%d\t%ld\t%d\t%d\t%d\t%d\t%d\t%95[^\r\n]",
                       &k, &e->unix_ts, &e->rssi_dbm, &e->freq_mhz,
                       &e->count, &e->open_count, &e->best_ch, e->text) >= 7) {
                e->kind = (fl_entry_kind_t)k;
                out->n_entries++;
            }
        } else if (line[0] == 'W' && line[1] == '\t' && out->n_last_wifi < FL_MAX_SNAP_APS) {
            fl_ap_rec_t *w = &out->last_wifi[out->n_last_wifi];
            memset(w, 0, sizeof *w);
            if (sscanf(line + 2, "%d\t%d\t%7[^\t]\t%17[^\t]\t%32[^\r\n]",
                       &w->channel, &w->rssi, w->sec, w->bssid, w->ssid) >= 4) {
                out->n_last_wifi++;
            }
        } else if (line[0] == 'B' && line[1] == '\t' && out->n_last_ble < FL_MAX_SNAP_BLE) {
            unsigned k = 0, u = 0;
            int r = 0;
            fl_ble_rec_t *b = &out->last_ble[out->n_last_ble];
            memset(b, 0, sizeof *b);
            if (sscanf(line + 2, "%u\t%d\t%u\t%31[^\r\n]", &k, &r, &u, b->label) >= 3) {
                b->kind = (uint8_t)k;
                b->rssi = (int8_t)r;
                b->in_use = (uint8_t)u;
                out->n_last_ble++;
            }
        }
    }
    fclose(fp);
    return 0;
}

static int cmp_meta_desc(const void *a, const void *b)
{
    const fl_session_meta_t *ma = (const fl_session_meta_t *)a;
    const fl_session_meta_t *mb = (const fl_session_meta_t *)b;
    if (ma->started_ts != mb->started_ts)
        return ma->started_ts > mb->started_ts ? -1 : 1;
    return strcmp(mb->id, ma->id);
}

int fl_list_sessions(const char *dir, fl_session_meta_t *out, int max_out)
{
    if (!dir || !out || max_out <= 0)
        return 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        size_t len = strlen(de->d_name);
        if (len < 5 || strcmp(de->d_name + len - 4, ".fls") != 0)
            continue;
        char full[512];
        int fn = snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        if (fn < 0 || (size_t)fn >= sizeof full)
            continue;
        fl_session_t tmp;
        if (fl_load_session(full, &tmp) == 0) {
            int at = n;
            if (n == max_out) {        /* full: the oldest makes room for a newer one */
                at = 0;
                for (int i = 1; i < n; i++)
                    if (out[i].started_ts < out[at].started_ts)
                        at = i;
                if (tmp.started_ts <= out[at].started_ts)
                    continue;
            } else {
                n++;
            }
            fl_session_meta_t *m = &out[at];
            memset(m, 0, sizeof *m);
            snprintf(m->id, sizeof m->id, "%s", tmp.id);
            snprintf(m->title, sizeof m->title, "%s", tmp.title);
            snprintf(m->zone, sizeof m->zone, "%s", tmp.zone);
            snprintf(m->filename, sizeof m->filename, "%.*s",
                     (int)sizeof m->filename - 1, de->d_name);
            m->started_ts = tmp.started_ts;
            m->updated_ts = tmp.updated_ts;
            m->n_entries = tmp.n_entries;
            m->n_wifi = tmp.total_wifi_seen;
            m->n_ble = tmp.total_ble_seen;
            m->peak_wifi_rssi = tmp.peak_wifi_rssi;
        }
    }
    closedir(d);
    if (n > 1)
        qsort(out, (size_t)n, sizeof out[0], cmp_meta_desc);
    return n;
}

static void json_str(FILE *fp, const char *s)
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

int fl_export_json(const fl_session_t *s, const char *path)
{
    if (!s || !path || !path[0])
        return -1;
    FILE *fp = fopen(path, "w");
    if (!fp)
        return -1;
    fprintf(fp, "{\n  \"id\": ");
    json_str(fp, s->id);
    fprintf(fp, ",\n  \"title\": ");
    json_str(fp, s->title);
    fprintf(fp, ",\n  \"zone\": ");
    json_str(fp, s->zone);
    fprintf(fp, ",\n  \"started_ts\": %ld,\n  \"updated_ts\": %ld,\n",
            s->started_ts, s->updated_ts);
    fprintf(fp, "  \"total_wifi\": %d,\n  \"total_ble\": %d,\n  \"entries\": [\n",
            s->total_wifi_seen, s->total_ble_seen);
    for (int i = 0; i < s->n_entries; i++) {
        const fl_entry_t *e = &s->entries[i];
        fprintf(fp, "    {\"kind\": \"%s\", \"ts\": %ld, \"rssi\": %d, \"freq_mhz\": %d, \"count\": %d, \"text\": ",
                fl_entry_kind_label(e->kind), e->unix_ts, e->rssi_dbm, e->freq_mhz, e->count);
        json_str(fp, e->text);
        fprintf(fp, "}%s\n", i + 1 < s->n_entries ? "," : "");
    }
    fprintf(fp, "  ],\n  \"wifi_snapshot\": [\n");
    for (int i = 0; i < s->n_last_wifi; i++) {
        const fl_ap_rec_t *w = &s->last_wifi[i];
        fprintf(fp, "    {\"ssid\": ");
        json_str(fp, w->ssid);
        fprintf(fp, ", \"bssid\": ");
        json_str(fp, w->bssid);
        fprintf(fp, ", \"channel\": %d, \"rssi\": %d, \"sec\": ", w->channel, w->rssi);
        json_str(fp, w->sec);
        fprintf(fp, "}%s\n", i + 1 < s->n_last_wifi ? "," : "");
    }
    fprintf(fp, "  ],\n  \"ble_snapshot\": [\n");
    for (int i = 0; i < s->n_last_ble; i++) {
        const fl_ble_rec_t *b = &s->last_ble[i];
        fprintf(fp, "    {\"label\": ");
        json_str(fp, b->label);
        fprintf(fp, ", \"kind\": \"%s\", \"rssi\": %d, \"in_use\": %s}%s\n",
                ble_kind_text(b->kind), (int)b->rssi, b->in_use ? "true" : "false",
                i + 1 < s->n_last_ble ? "," : "");
    }
    fprintf(fp, "  ]\n}\n");
    return fclose(fp) == 0 ? 0 : -1;
}

static void csv_cell(FILE *fp, const char *s)
{
    fputc('"', fp);
    for (; s && *s; s++) {
        if (*s == '"')
            fputc('"', fp);
        if ((unsigned char)*s >= 0x20)
            fputc(*s, fp);
    }
    fputc('"', fp);
}

int fl_export_csv(const fl_session_t *s, const char *path)
{
    if (!s || !path || !path[0])
        return -1;
    FILE *fp = fopen(path, "w");
    if (!fp)
        return -1;
    fprintf(fp, "session_id,zone,timestamp,kind,rssi_dbm,freq_mhz,count,detail\r\n");
    for (int i = 0; i < s->n_entries; i++) {
        const fl_entry_t *e = &s->entries[i];
        csv_cell(fp, s->id);
        fputc(',', fp);
        csv_cell(fp, s->zone);
        fprintf(fp, ",%ld,%s,%d,%d,%d,",
                e->unix_ts, fl_entry_kind_label(e->kind),
                e->rssi_dbm, e->freq_mhz, e->count);
        csv_cell(fp, e->text);
        fprintf(fp, "\r\n");
    }
    return fclose(fp) == 0 ? 0 : -1;
}
