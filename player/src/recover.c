#include "recover.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define WIN (256 * 1024)
#define MAX_JPG (60ull << 20)
#define MAX_DOC (100ull << 20)
#define MAX_VID (3800ull << 20)        /* a file on FAT32 is never larger than 4 GB */
#define KEEP_FREE (50ull << 20)        /* left on the card */

typedef struct {
    int fd;
    uint64_t base, size;               /* of the file system, in the device */
    /* which room is free */
    enum { ALL, FAT16, FAT32, EXFAT } kind;
    uint64_t heap, map;                /* the first cluster; the FAT or the bitmap */
    uint32_t clus, n_clus;
    uint8_t mbuf[4096];
    uint64_t mat;                      /* what mbuf holds, ~0: nothing */
    /* a window over the device */
    uint8_t *win;
    uint64_t wat;
    int wn;
    uint64_t start;                    /* the file being looked at begins here */
} dev_t_;

static uint32_t r16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }
static uint32_t b16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t b32(const uint8_t *p) { return b16(p) << 16 | b16(p + 2); }

static int raw(dev_t_ *d, uint64_t at, void *b, size_t n)
{
    uint8_t *p = b;
    while (n) {
        ssize_t k = pread(d->fd, p, n, (off_t)(d->base + at));
        if (k <= 0)
            return -1;
        p += k;
        at += (uint64_t)k;
        n -= (size_t)k;
    }
    return 0;
}

static int map_byte(dev_t_ *d, uint64_t at)
{
    uint64_t blk = at & ~(uint64_t)(sizeof d->mbuf - 1);
    if (d->mat != blk) {
        d->mat = ~0ull;
        if (raw(d, blk, d->mbuf, sizeof d->mbuf) != 0)
            return -1;
        d->mat = blk;
    }
    return d->mbuf[at - blk];
}

/* Is the cluster this byte is in free? */
static int is_free(dev_t_ *d, uint64_t at)
{
    if (d->kind == ALL)
        return 1;
    if (at < d->heap)
        return 0;
    uint64_t c = (at - d->heap) / d->clus;
    if (c >= d->n_clus)
        return 0;
    if (d->kind == EXFAT) {
        int b = map_byte(d, d->map + c / 8);
        return b >= 0 && !(b >> (c % 8) & 1);
    }
    c += 2;
    int w = d->kind == FAT32 ? 4 : 2, used = 0;
    for (int i = 0; i < w; i++) {
        int b = map_byte(d, d->map + c * (unsigned)w + (unsigned)i);
        if (b < 0)
            return 0;
        used |= i == 3 ? b & 0x0f : b;
    }
    return !used;
}

/* Bytes of the file that begins at d->start. NULL where it runs into room in use. */
static const uint8_t *at(dev_t_ *d, uint64_t off, int n)
{
    uint64_t a = d->start + off;
    if (a + (unsigned)n > d->size)
        return NULL;
    if (d->wn < n || a < d->wat || a + (unsigned)n > d->wat + (unsigned)d->wn) {
        uint64_t left = d->size - a;
        int k = left < WIN ? (int)left : WIN;
        if (d->kind != ALL) {          /* only as far as the room is free */
            uint64_t c = d->heap + (a - d->heap) / d->clus * d->clus, end = a;
            while (end < a + (unsigned)k && is_free(d, c))
                end = c += d->clus;
            if (end < a + (unsigned)k)
                k = (int)(end - a);
        }
        d->wn = 0;
        if (k < n || raw(d, a, d->win, (size_t)k) != 0)
            return NULL;
        d->wat = a;
        d->wn = k;
    }
    return d->win + (a - d->wat);
}

/* ---- How long is it? 0: not whole. ---- */

static uint64_t len_jpg(dev_t_ *d)
{
    uint64_t o = 2;
    int scans = 0;
    while (o < MAX_JPG) {
        const uint8_t *p = at(d, o, 4);
        if (!p || p[0] != 0xff)
            return 0;
        int m = p[1];
        if (m == 0xff) {
            o++;
            continue;
        }
        if (m == 0xd9)
            return scans ? o + 2 : 0;
        if (m == 0xd8 || m == 0x00 || (m >= 0xd0 && m <= 0xd7) || b16(p + 2) < 2)
            return 0;
        o += 2 + b16(p + 2);
        if (m != 0xda)
            continue;
        scans++;                       /* the picture itself, to the next real marker */
        for (;; o++) {
            p = at(d, o, 2);
            if (!p || o >= MAX_JPG)
                return 0;
            if (p[0] == 0xff && p[1] != 0 && p[1] != 0xff && !(p[1] >= 0xd0 && p[1] <= 0xd7))
                break;
        }
    }
    return 0;
}

static uint64_t len_png(dev_t_ *d)
{
    for (uint64_t o = 8; o < MAX_JPG * 2;) {
        const uint8_t *p = at(d, o, 8);
        if (!p)
            return 0;
        for (int i = 4; i < 8; i++)
            if ((p[i] | 32) < 'a' || (p[i] | 32) > 'z')
                return 0;
        uint64_t n = b32(p);
        int end = memcmp(p + 4, "IEND", 4) == 0;
        o += 12 + n;
        if (end)
            return at(d, o - 1, 1) ? o : 0;
    }
    return 0;
}

/* A PDF may hold several "%%EOF"; the last one before 2 MB of anything else. */
static uint64_t len_pdf(dev_t_ *d)
{
    uint64_t end = 0;
    for (uint64_t o = 5; o < MAX_DOC && (!end || o < end + (2u << 20)); o++) {
        const uint8_t *p = at(d, o, 5);
        if (!p)
            break;
        if (p[0] != '%')
            continue;
        if (memcmp(p, "%%EOF", 5) == 0) {
            end = o + 5;
            const uint8_t *q = at(d, end, 2);
            if (q && q[0] == '\r')
                end++, q++;
            if (q && q[0] == '\n')
                end++;
        } else if (end && memcmp(p, "%PDF-", 5) == 0) {
            break;
        }
    }
    return end;
}

static uint64_t len_zip(dev_t_ *d)
{
    for (uint64_t o = 30; o < MAX_DOC; o++) {
        const uint8_t *p = at(d, o, 22);
        if (!p)
            return 0;
        if (p[0] == 'P' && p[1] == 'K' && p[2] == 5 && p[3] == 6 && (uint64_t)r32(p + 12) + r32(p + 16) == o)
            return o + 22 + r16(p + 20);   /* it knows its own place: the right end */
    }
    return 0;
}

static uint64_t len_mp4(dev_t_ *d)
{
    int moov = 0, data = 0;
    uint64_t o = 0;
    while (o < MAX_VID) {
        const uint8_t *p = at(d, o, 16);
        uint64_t n = p ? b32(p) : 0;
        int ok = p != NULL;
        for (int i = 4; ok && i < 8; i++)
            ok = p[i] >= 0x20 && p[i] < 0x7f;
        if (ok && n == 1)
            n = (uint64_t)b32(p + 8) << 32 | b32(p + 12);
        if (!ok || n < 8)
            break;
        static const char *const box[] = {"ftyp", "moov", "mdat", "free", "skip", "wide", "udta", "meta", "uuid", "moof", "mfra", "sidx", "styp", "pnot"};
        int known = 0;
        for (unsigned i = 0; i < sizeof box / sizeof box[0]; i++)
            known |= memcmp(p + 4, box[i], 4) == 0;
        if (!known)
            break;
        moov |= memcmp(p + 4, "moov", 4) == 0 || memcmp(p + 4, "meta", 4) == 0;
        data |= memcmp(p + 4, "mdat", 4) == 0;
        if (!at(d, o + n - 1, 1))
            return 0;
        o += n;
    }
    return moov && data ? o : 0;
}

/* Everything from start to end free, not only where the parser looked? */
static int whole(dev_t_ *d, uint64_t n)
{
    if (d->kind == ALL)
        return d->start + n <= d->size;
    for (uint64_t o = 0; o < n; o += d->clus)
        if (!is_free(d, d->start + o))
            return 0;
    return 1;
}

/* ---- The file system ---- */

static int bpb(dev_t_ *d)
{
    uint8_t s[512];
    d->mat = ~0ull;
    if (raw(d, 0, s, sizeof s) != 0 || s[510] != 0x55 || s[511] != 0xaa)
        return -1;
    if (memcmp(s + 3, "EXFAT   ", 8) == 0) {
        unsigned bs = s[108], cs = s[109];
        if (bs < 9 || bs > 12 || bs + cs > 25)
            return -1;
        uint64_t sec = 1ull << bs;
        d->clus = 1u << (bs + cs);
        d->heap = r32(s + 88) * sec;
        d->n_clus = r32(s + 92);
        uint64_t root = d->heap + (uint64_t)(r32(s + 96) - 2) * d->clus;
        for (unsigned i = 0; i < d->clus / 32; i++) {        /* the bitmap's own entry */
            uint8_t e[32];
            if (raw(d, root + i * 32ull, e, 32) != 0 || e[0] == 0)
                break;
            if (e[0] == 0x81) {
                d->map = d->heap + (uint64_t)(r32(e + 20) - 2) * d->clus;
                d->kind = EXFAT;
                return 0;
            }
        }
        return -1;
    }
    unsigned sec = r16(s + 11), spc = s[13], fats = s[16];
    if ((sec != 512 && sec != 1024 && sec != 2048 && sec != 4096) || !spc || (spc & (spc - 1)) || !fats || fats > 2)
        return -1;
    uint64_t fsz = r16(s + 22) ? r16(s + 22) : r32(s + 36);
    uint64_t tot = r16(s + 19) ? r16(s + 19) : r32(s + 32);
    uint64_t data = r16(s + 14) + fats * fsz + (r16(s + 17) * 32 + sec - 1) / sec;
    if (!fsz || tot <= data)
        return -1;
    d->clus = sec * spc;
    d->n_clus = (uint32_t)((tot - data) / spc);
    if (d->n_clus < 4085)
        return -1;                     /* FAT12: too small to matter */
    d->kind = d->n_clus < 65525 ? FAT16 : FAT32;
    d->map = (uint64_t)r16(s + 14) * sec;
    d->heap = data * sec;
    return 0;
}

/* The disk itself, or its first partition. Neither known: all of it. */
static void find_fs(dev_t_ *d)
{
    uint64_t size = d->size;
    uint8_t s[512];
    if (bpb(d) == 0)
        return;
    if (raw(d, 0, s, sizeof s) == 0 && s[510] == 0x55 && s[511] == 0xaa) {
        uint64_t first = (uint64_t)r32(s + 446 + 8) * 512;
        if (s[446 + 4] == 0xee) {      /* GPT: the first entry, usually at sector 2 */
            uint8_t g[128];
            for (int i = 0; i < 4; i++) {
                if (raw(d, 1024 + (unsigned)i * 128, g, sizeof g) != 0)
                    break;
                d->base = ((uint64_t)r32(g + 36) << 32 | r32(g + 32)) * 512;
                if (d->base && d->base < size && (d->size = size - d->base, bpb(d) == 0))
                    return;
                d->base = 0;
            }
        } else if (first && first < size) {
            d->base = first;
            d->size = size - first;
            if (bpb(d) == 0)
                return;
        }
    }
    d->base = 0;
    d->size = size;
    d->kind = ALL;
    d->clus = 4096;
    d->heap = 0;
}

/* ---- Saving ---- */

static const char *save(dev_t_ *d, uint64_t n, const char *dir, const char *ext, rv_info_t *info, const volatile int *stop)
{
    char p[600], name[24];
    struct statvfs v;
    int k = 1;
    for (int i = 0; i < RV_KINDS; i++)
        k += info->found[i];
    if (statvfs(dir, &v) == 0 && (uint64_t)v.f_bavail * v.f_frsize < n + KEEP_FREE)
        return "The card is full";
    do
        snprintf(name, sizeof name, "%04d.%s", k++, ext), snprintf(p, sizeof p, "%s/%s", dir, name);
    while (access(p, F_OK) == 0 && k < 100000);
    FILE *f = fopen(p, "wb");
    if (!f)
        return "The card is read-only";
    d->wn = 0;                         /* the window is lent for the copy */
    int bad = 0;
    for (uint64_t o = 0; o < n && !bad && !*stop; o += WIN) {
        size_t m = n - o < WIN ? (size_t)(n - o) : WIN;
        bad = raw(d, d->start + o, d->win, m) != 0 || fwrite(d->win, 1, m, f) != m;
    }
    bad |= fclose(f) != 0;
    if (bad || *stop) {
        unlink(p);
        return bad ? "The card is full, or the stick went away" : NULL;
    }
    snprintf(info->last, sizeof info->last, n >= 1048576 ? "%s, %.1f MB" : "%s, %.0f KB", name, n >= 1048576 ? (double)n / 1048576 : (double)n / 1024);
    return NULL;
}

/* What begins with these bytes? -1: nothing we know. */
static int kind_of(const uint8_t *p, const char **ext)
{
    if (p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff && p[3] >= 0xc0)
        return *ext = "jpg", RV_JPG;
    if (memcmp(p, "\x89PNG\r\n\x1a\n", 8) == 0)
        return *ext = "png", RV_PNG;
    if (memcmp(p, "%PDF-", 5) == 0)
        return *ext = "pdf", RV_PDF;
    if (memcmp(p, "PK\3\4", 4) == 0)
        return *ext = "zip", RV_ZIP;
    if (memcmp(p + 4, "ftyp", 4) == 0) {
        *ext = memcmp(p + 8, "qt  ", 4) == 0 ? "mov" : memcmp(p + 8, "M4A", 3) == 0 ? "m4a"
             : memcmp(p + 8, "hei", 3) == 0 || memcmp(p + 8, "mif", 3) == 0 ? "heic" : "mp4";
        return memcmp(*ext, "heic", 4) == 0 ? RV_JPG : RV_VID;
    }
    return -1;
}

/* Word, Excel and PowerPoint files are zips; the names inside tell. */
static const char *zip_ext(dev_t_ *d, uint64_t n)
{
    int m = n < 60000 ? (int)n : 60000;
    const uint8_t *p = at(d, n - (unsigned)m, m);
    for (int i = 0; p && i + 5 < m; i++) {
        if (memcmp(p + i, "word/", 5) == 0)
            return "docx";
        if (memcmp(p + i, "ppt/", 4) == 0)
            return "pptx";
        if (memcmp(p + i, "xl/w", 4) == 0)
            return "xlsx";
    }
    return "zip";
}

int rv_scan(const char *src, const char *dir, rv_info_t *info, void (*tell)(const rv_info_t *), const volatile int *stop)
{
    static dev_t_ d;
    static uint8_t win[WIN], head[WIN];
    memset(info, 0, sizeof *info);
    memset(&d, 0, sizeof d);
    info->state = RV_RUNNING;
    d.win = win;
    d.fd = open(src, O_RDONLY);
    off_t end = d.fd >= 0 ? lseek(d.fd, 0, SEEK_END) : -1;
    const char *bad = end <= 0 ? "The stick cannot be read" : NULL;
    if (!bad && mkdir(dir, 0755) != 0 && errno != EEXIST)
        bad = "The card is read-only";
    if (!bad) {
        d.size = (uint64_t)end;
        find_fs(&d);
        info->all = d.kind == ALL;
        info->total = d.kind == ALL ? d.size : d.heap + (uint64_t)d.n_clus * d.clus;
        if (info->total > d.size)
            info->total = d.size;
    }
    tell(info);
    uint64_t o = d.heap;
    const unsigned step = d.clus;
    while (!bad && !*stop && o < info->total) {
        /* A block at a time, passing over what is in use. */
        while (o < info->total && !is_free(&d, o))
            o += step;
        if (o >= info->total)
            break;
        uint64_t left = info->total - o, next = o;
        size_t n = left < WIN ? (size_t)left : WIN;
        if (raw(&d, o, head, n) != 0) {     /* a bad spot: go round it */
            o += step;
            continue;
        }
        for (size_t i = 0; i + 16 <= n && !bad && !*stop; i += step < WIN ? step : WIN) {
            const char *ext = "";
            next = o + i;
            int k = is_free(&d, next) ? kind_of(head + i, &ext) : -1;
            if (k < 0)
                continue;
            d.start = next;
            d.wn = 0;
            uint64_t len = k == RV_PNG ? len_png(&d) : k == RV_PDF ? len_pdf(&d) : k == RV_ZIP ? len_zip(&d)
                         : ext[0] == 'j' ? len_jpg(&d) : len_mp4(&d);
            if (len < 128 || !whole(&d, len)) {
                info->broken++;
                continue;
            }
            if (k == RV_ZIP)
                ext = zip_ext(&d, len);
            bad = save(&d, len, dir, ext, info, stop);
            if (bad || *stop)
                break;
            info->found[k]++;
            info->done = next;
            tell(info);
            /* On behind it. Inside the block: go on there; else a new block. */
            uint64_t past = (len + step - 1) / step * step;
            if (i + past >= n) {
                next = next + past - step;
                break;
            }
            i += (size_t)past - step;
            next = o + i;
        }
        o = next + step;
        if (step > WIN && o < next + step)
            o = next + step;
        info->done = o < info->total ? o : info->total;
        tell(info);
    }
    if (d.fd >= 0)
        close(d.fd);
    info->state = bad ? RV_FAILED : *stop ? RV_STOPPED : RV_DONE;
    snprintf(info->why, sizeof info->why, "%s", bad ? bad : "");
    tell(info);
    return bad || *stop ? -1 : 0;
}

/* ---- On its own thread ---- */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static rv_info_t pub;
static volatile int stop_it;
static char job_src[128], job_dir[512];

static void publish(const rv_info_t *i)
{
    pthread_mutex_lock(&mu);
    pub = *i;
    pthread_mutex_unlock(&mu);
}

static void *work(void *arg)
{
    static rv_info_t i;
    (void)arg;
    (void)rv_scan(job_src, job_dir, &i, publish, &stop_it);
    return NULL;
}

int rv_start(const char *src, const char *dir)
{
    pthread_t t;
    pthread_mutex_lock(&mu);
    int busy = pub.state == RV_RUNNING;
    if (!busy) {
        memset(&pub, 0, sizeof pub);
        pub.state = RV_RUNNING;
    }
    pthread_mutex_unlock(&mu);
    if (busy)
        return -1;
    snprintf(job_src, sizeof job_src, "%s", src);
    snprintf(job_dir, sizeof job_dir, "%s", dir);
    stop_it = 0;
    if (pthread_create(&t, NULL, work, NULL) != 0) {
        pthread_mutex_lock(&mu);
        pub.state = RV_IDLE;
        pthread_mutex_unlock(&mu);
        return -1;
    }
    pthread_detach(t);
    return 0;
}

void rv_stop(void) { stop_it = 1; }

void rv_get(rv_info_t *out)
{
    pthread_mutex_lock(&mu);
    *out = pub;
    pthread_mutex_unlock(&mu);
}

/* ---- What is plugged in ---- */

static void line_of(const char *path, char *out, size_t cap)
{
    FILE *f = fopen(path, "r");
    out[0] = '\0';
    if (!f)
        return;
    if (!fgets(out, (int)cap, f))
        out[0] = '\0';
    fclose(f);
    size_t n = strlen(out);
    while (n && (out[n - 1] == '\n' || out[n - 1] == ' '))
        out[--n] = '\0';
}

int rv_sources(const char *sys, const char *dev, rv_source_t *out, int max)
{
    char p[300], v[64], vendor[32], model[32];
    int n = 0;
    snprintf(p, sizeof p, "%s/block", sys);
    DIR *d = opendir(p);
    for (struct dirent *e; d && n < max && (e = readdir(d));) {
        if (strncmp(e->d_name, "sd", 2) != 0 || strlen(e->d_name) > 8)
            continue;
        snprintf(p, sizeof p, "%s/block/%.8s/size", sys, e->d_name);
        line_of(p, v, sizeof v);
        out[n].bytes = strtoull(v, NULL, 10) * 512;
        if (!out[n].bytes)
            continue;                  /* a card reader without a card */
        snprintf(p, sizeof p, "%s/block/%.8s/device/vendor", sys, e->d_name);
        line_of(p, vendor, sizeof vendor);
        snprintf(p, sizeof p, "%s/block/%.8s/device/model", sys, e->d_name);
        line_of(p, model, sizeof model);
        snprintf(out[n].name, sizeof out[n].name, "%s%s%s", vendor, vendor[0] && model[0] ? " " : "", model);
        if (!out[n].name[0])
            snprintf(out[n].name, sizeof out[n].name, "USB stick");
        snprintf(out[n].dev, sizeof out[n].dev, "%.40s/%.8s", dev, e->d_name);
        n++;
    }
    if (d)
        closedir(d);
    return n;
}
