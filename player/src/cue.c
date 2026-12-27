#include "cue.h"

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const char *skip_ws(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

static int starts_kw(const char *s, const char *kw)
{
    while (*kw) {
        if (toupper((unsigned char)*s) != toupper((unsigned char)*kw))
            return 0;
        s++;
        kw++;
    }
    return *s == ' ' || *s == '\t' || *s == '\0';
}

/* Extracts either a double-quoted value or the remaining trimmed token. */
static void extract_value(const char *s, char *out, size_t cap)
{
    s = skip_ws(s);
    size_t i = 0;
    if (*s == '"') {
        s++;
        while (*s && *s != '"') {
            if (i + 1 < cap)
                out[i++] = *s;
            s++;
        }
        out[i] = '\0';
        return;
    }
    while (*s && *s != '\r' && *s != '\n') {
        if (i + 1 < cap)
            out[i++] = *s;
        s++;
    }
    while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == '\t'))
        i--;
    out[i] = '\0';
}

/* Extracts filename from: FILE "Album.flac" WAVE  or  FILE Album.flac FLAC */
static void extract_filename(const char *s, char *out, size_t cap)
{
    s = skip_ws(s);
    if (*s == '"') {
        extract_value(s, out, cap);
        return;
    }
    size_t i = 0;
    while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') {
        if (i + 1 < cap)
            out[i++] = *s;
        s++;
    }
    out[i] = '\0';
}

/* A FILE must stay inside the sheet's folder: no absolute path, no "..". */
static int file_is_unsafe(const char *f)
{
    if (f[0] == '/' || f[0] == '\\')
        return 1;
    const char *seg = f;
    for (const char *p = f;; p++) {
        if (*p == '/' || *p == '\\' || *p == '\0') {
            if (p - seg == 2 && seg[0] == '.' && seg[1] == '.')
                return 1;
            if (*p == '\0')
                return 0;
            seg = p + 1;
        }
    }
}

static int parse_2digits(const char *s, unsigned *out)
{
    if (!isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[1]))
        return -1;
    *out = (unsigned)(s[0] - '0') * 10u + (unsigned)(s[1] - '0');
    return 0;
}

int cue_parse_time(const char *ts, uint64_t *out_ms)
{
    if (!ts || !out_ms)
        return -1;
    ts = skip_ws(ts);

    /* Minutes may be 2+ digits (albums > 99 min); SS and FF are 2 digits. */
    unsigned mins = 0;
    int mlen = 0;
    while (isdigit((unsigned char)*ts) && mlen < 4) {
        mins = mins * 10u + (unsigned)(*ts - '0');
        ts++;
        mlen++;
    }
    if (mlen == 0 || *ts != ':')
        return -1;
    ts++;

    unsigned secs = 0, frames = 0;
    if (parse_2digits(ts, &secs) != 0 || ts[2] != ':')
        return -1;
    ts += 3;
    if (parse_2digits(ts, &frames) != 0)
        return -1;
    if (secs >= 60u || frames >= 75u)
        return -1;

    uint64_t total_frames = ((uint64_t)mins * 60ULL + (uint64_t)secs) * 75ULL + (uint64_t)frames;
    /* Round to nearest millisecond: frames * 1000 / 75 = frames * 40 / 3 */
    *out_ms = (total_frames * 40ULL + 1ULL) / 3ULL;
    return 0;
}

int cue_parse(const char *text, uint64_t total_ms, cue_sheet_t *out)
{
    if (!text || !out)
        return -1;
    memset(out, 0, sizeof *out);

    /* Skip UTF-8 BOM if present */
    if ((unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF) {
        text += 3;
    }

    int cur = -1;                   /* -1: album lines; -2: inside a refused TRACK */
    char cur_file[CUE_STR_MAX] = "";
    int has_idx01[CUE_MAX_TRACKS];
    memset(has_idx01, 0, sizeof has_idx01);

    const char *p = text;
    char line[512];
    while (*p) {
        size_t len = 0;
        while (*p && *p != '\n') {
            if (len + 1 < sizeof line)
                line[len++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t'))
            len--;
        line[len] = '\0';

        const char *s = skip_ws(line);
        if (!*s)
            continue;

        if (starts_kw(s, "FILE")) {
            /* One FILE per track (EAC "split" sheets) or one for all. */
            extract_filename(s + 4, cur_file, sizeof cur_file);
            if (file_is_unsafe(cur_file))
                return -1;
            if (!out->file[0])
                snprintf(out->file, sizeof out->file, "%s", cur_file);
        } else if (starts_kw(s, "TRACK")) {
            const char *arg = skip_ws(s + 5);
            unsigned num = 0;
            int digits = 0;
            while (isdigit((unsigned char)*arg) && digits < 3) {
                num = num * 10u + (unsigned)(*arg - '0');
                arg++;
                digits++;
            }
            if (digits > 0 && num >= 1u && num <= 99u && out->ntracks < CUE_MAX_TRACKS) {
                cur = out->ntracks++;
                cue_track_t *t = &out->tracks[cur];
                memset(t, 0, sizeof *t);
                t->number = (int)num;
                snprintf(t->file, sizeof t->file, "%s", cur_file);
            } else {
                cur = -2;   /* its TITLE and INDEX lines must not land on the track before */
            }
        } else if (starts_kw(s, "TITLE")) {
            if (cur == -2)
                continue;
            if (cur < 0)
                extract_value(s + 5, out->title, sizeof out->title);
            else
                extract_value(s + 5, out->tracks[cur].title, sizeof out->tracks[cur].title);
        } else if (starts_kw(s, "PERFORMER")) {
            if (cur == -2)
                continue;
            if (cur < 0)
                extract_value(s + 9, out->performer, sizeof out->performer);
            else
                extract_value(s + 9, out->tracks[cur].performer, sizeof out->tracks[cur].performer);
        } else if (starts_kw(s, "INDEX") && cur >= 0) {
            const char *arg = skip_ws(s + 5);
            unsigned idx = 0;
            if (parse_2digits(arg, &idx) == 0 && (arg[2] == ' ' || arg[2] == '\t')) {
                uint64_t ms = 0;
                if (cue_parse_time(arg + 3, &ms) == 0) {
                    if (idx == 1u) {
                        out->tracks[cur].start_ms = ms;
                        has_idx01[cur] = 1;
                        /* a pregap in the file before: INDEX 01 decides */
                        snprintf(out->tracks[cur].file, sizeof out->tracks[cur].file, "%s", cur_file);
                    } else if (idx == 0u && !has_idx01[cur]) {
                        out->tracks[cur].start_ms = ms;
                    }
                }
            }
        }
    }

    if (out->ntracks == 0)
        return -1;

    for (int i = 0; i < out->ntracks; i++) {
        cue_track_t *t = &out->tracks[i];
        if (!t->performer[0] && out->performer[0])
            snprintf(t->performer, sizeof t->performer, "%s", out->performer);
        if (i + 1 < out->ntracks && strcmp(out->tracks[i + 1].file, t->file) == 0) {
            if (out->tracks[i + 1].start_ms < t->start_ms)
                return -1;      /* INDEX going backwards in one file: broken sheet */
            t->end_ms = out->tracks[i + 1].start_ms;
        } else if (i + 1 < out->ntracks) {
            t->end_ms = 0;      /* the next track is in another file: this one runs to its end */
        } else {
            t->end_ms = total_ms > t->start_ms ? total_ms : 0;
        }
    }
    return 0;
}

int cue_track_at_ms(const cue_sheet_t *sheet, uint64_t pos_ms)
{
    if (!sheet || sheet->ntracks <= 0)
        return -1;
    int hit = 0;
    for (int i = 0; i < sheet->ntracks; i++) {
        if (pos_ms >= sheet->tracks[i].start_ms)
            hit = i;
        else
            break;
    }
    return hit;
}

int cue_track_in_file(const cue_sheet_t *sheet, const char *file, uint64_t pos_ms)
{
    if (!sheet || !file)
        return -1;
    int hit = -1;
    for (int i = 0; i < sheet->ntracks; i++) {
        if (strcmp(sheet->tracks[i].file, file) != 0)
            continue;
        if (hit < 0 || pos_ms >= sheet->tracks[i].start_ms)
            hit = i;
        else
            break;
    }
    return hit;
}
