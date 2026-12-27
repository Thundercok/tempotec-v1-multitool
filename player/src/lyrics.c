#include "lyrics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tags.h"

static int digits(const char *p, int n)
{
    for (int i = 0; i < n; i++)
        if (p[i] < '0' || p[i] > '9')
            return 0;
    return 1;
}

/* "[mm:ss]", "[mm:ss.x]", "[mm:ss.xx]", "[mm:ss.xxx]" or ":" for "." at `p`
 * (after '['), ending at `end` (the ']'). Returns ms, or -1. */
static long lrc_time(const char *p, const char *end)
{
    const char *colon = memchr(p, ':', (size_t)(end - p));
    if (!colon || colon == p || colon - p > 3 || !digits(p, (int)(colon - p)))
        return -1;
    const char *s = colon + 1;
    if (end - s < 2 || !digits(s, 2))
        return -1;
    long mm = strtol(p, NULL, 10), ss = (s[0] - '0') * 10 + (s[1] - '0'), frac = 0;
    if (ss > 59)
        return -1;
    const char *f = s + 2;
    if (f < end) {
        if ((*f != '.' && *f != ':') || end - f - 1 < 1 || end - f - 1 > 3 || !digits(f + 1, (int)(end - f - 1)))
            return -1;
        int k = (int)(end - f - 1);
        frac = strtol(f + 1, NULL, 10);
        frac = k == 1 ? frac * 100 : k == 2 ? frac * 10 : frac;
    }
    return (mm * 60 + ss) * 1000 + frac;
}

static int add_text(lyrics_t *l, const char *s, size_t len)
{
    if (len > LRC_LINE_MAX) {
        len = LRC_LINE_MAX;
        /* Do not cut inside a UTF-8 sequence. */
        while (len && ((unsigned char)s[len] & 0xC0) == 0x80)
            len--;
    }
    if (l->used + len + 1 > LRC_TEXT)
        return -1;
    int off = (int)l->used;
    memcpy(l->text + l->used, s, len);
    l->text[l->used + len] = '\0';
    l->used += len + 1;
    return off;
}

static int cmp_line(const void *a, const void *b)
{
    const lrc_line_t *x = a, *y = b;
    if (x->ms != y->ms)
        return x->ms < y->ms ? -1 : 1;
    return x->off < y->off ? -1 : x->off > y->off;
}

int lrc_parse(const char *src, lyrics_t *l)
{
    l->n = 0;
    l->synced = 0;
    l->used = 0;
    long offset = 0;
    if ((unsigned char)src[0] == 0xEF && (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF)
        src += 3;
    /* Two passes: timed lines win; plain lines only when there are none. */
    for (int pass = 0; pass < 2; pass++) {
        const char *p = src;
        while (*p) {
            const char *eol = strchr(p, '\n');
            if (!eol)
                eol = p + strlen(p);
            const char *q = p;
            long times[16];
            int nt = 0, tagged = 0;
            while (q < eol && *q == '[') {
                const char *close = memchr(q, ']', (size_t)(eol - q));
                if (!close)
                    break;
                long t = lrc_time(q + 1, close);
                if (t >= 0) {
                    if (nt < 16)
                        times[nt++] = t;
                } else {
                    tagged = 1;
                    if (close - q > 8 && strncmp(q + 1, "offset:", 7) == 0) {
                        long o = strtol(q + 8, NULL, 10);
                        /* keep ms - offset from overflowing a 32-bit long */
                        offset = o > 3600000L ? 3600000L : o < -3600000L ? -3600000L : o;
                    }
                }
                q = close + 1;
            }
            const char *te = eol;
            while (te > q && (te[-1] == '\r' || te[-1] == ' ' || te[-1] == '\t'))
                te--;
            while (q < te && (*q == ' ' || *q == '\t'))
                q++;
            if (pass == 0 && nt) {
                int off = add_text(l, q, (size_t)(te - q));
                for (int i = 0; i < nt && off >= 0 && l->n < LRC_LINES; i++)
                    l->line[l->n++] = (lrc_line_t){times[i], off};
                l->synced = 1;
            } else if (pass == 1 && !tagged && !nt && l->n < LRC_LINES) {
                /* Unsynced: keep one blank line between verses, not runs. */
                if (te > q || (l->n && l->text[l->line[l->n - 1].off]))
                    l->line[l->n].off = add_text(l, q, (size_t)(te - q));
                else
                    goto next;
                if (l->line[l->n].off < 0)
                    break;
                l->line[l->n++].ms = -1;
            }
        next:
            p = *eol ? eol + 1 : eol;
        }
        if (pass == 0 && l->synced)
            break;
    }
    if (l->synced) {
        qsort(l->line, (size_t)l->n, sizeof l->line[0], cmp_line);
        /* [offset:+N] shows the lines N ms sooner. */
        for (int i = 0; i < l->n; i++) {
            long t = l->line[i].ms - offset;
            l->line[i].ms = t < 0 ? 0 : t;
        }
    } else {
        while (l->n && !l->text[l->line[l->n - 1].off])
            l->n--;   /* trailing blank */
    }
    return l->n;
}

int lrc_at(const lyrics_t *l, long ms)
{
    if (!l->synced || !l->n || ms < l->line[0].ms)
        return -1;
    int lo = 0, hi = l->n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (l->line[mid].ms <= ms)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

const char *lrc_text(const lyrics_t *l, int i)
{
    return i >= 0 && i < l->n ? l->text + l->line[i].off : "";
}

int lrc_path_for(const char *audio, char *out, size_t size)
{
    const char *slash = strrchr(audio, '/');
    const char *dot = strrchr(audio, '.');
    size_t base = dot && (!slash || dot > slash) ? (size_t)(dot - audio) : strlen(audio);
    if (base + 5 > size)
        return -1;
    memcpy(out, audio, base);
    memcpy(out + base, ".lrc", 5);
    return 0;
}

int lyrics_load(const char *audio, lyrics_t *l)
{
    l->n = l->synced = 0;
    l->used = 0;
    char path[1024];
    if (lrc_path_for(audio, path, sizeof path) == 0) {
        FILE *f = fopen(path, "rb");
        if (!f) {
            memcpy(path + strlen(path) - 4, ".LRC", 4);
            f = fopen(path, "rb");
        }
        if (f) {
            char *buf = malloc(LRC_FILE_MAX + 1);
            if (buf) {
                size_t n = fread(buf, 1, LRC_FILE_MAX, f);
                buf[n] = '\0';
                lrc_parse(buf, l);
                free(buf);
            }
            fclose(f);
            if (l->n)
                return l->n;
        }
    }
    char *buf = malloc(LRC_TEXT);
    if (!buf)
        return 0;
    if (tags_lyrics(audio, buf, LRC_TEXT) > 0)
        lrc_parse(buf, l);
    free(buf);
    return l->n;
}
