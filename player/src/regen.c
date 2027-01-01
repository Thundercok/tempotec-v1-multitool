#define _GNU_SOURCE
#include "regen.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

#include "library.h"

#define RG_BLOCK 16384u
#define RG_DATA 32u
#define RG_PARITY 4u
#define RG_HEADER 72u
#define RG_MAGIC 0x31475256u
#define RG_VERSION 1u

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t worker;
static int started, cancel_requested;
static regen_mode_t mode;
static char source[LIB_PATH];
static regen_progress_t progress;
static unsigned char gf_exp[512], gf_log[256];
static unsigned char mul_table[RG_PARITY][RG_DATA][256];
static int gf_ready;

static uint32_t crc_update(uint32_t crc, const void *data, size_t n)
{
    const unsigned char *p = data;
    while (n--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

static uint32_t crc32(const void *data, size_t n)
{
    return ~crc_update(0xffffffffu, data, n);
}

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static uint32_t get32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put64(unsigned char *p, uint64_t v)
{
    put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32));
}

static uint64_t get64(const unsigned char *p)
{
    return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
}

static void gf_init(void)
{
    if (gf_ready) return;
    unsigned x = 1;
    for (int i = 0; i < 255; i++) {
        gf_exp[i] = (unsigned char)x;
        gf_log[x] = (unsigned char)i;
        x <<= 1;
        if (x & 0x100) x ^= 0x11d;
    }
    for (int i = 255; i < 512; i++) gf_exp[i] = gf_exp[i - 255];
    for (unsigned r = 0; r < RG_PARITY; r++) {
        for (unsigned d = 0; d < RG_DATA; d++) {
            unsigned v = r ^ (16u + d); /* disjoint Cauchy row/column values */
            unsigned inv = gf_exp[255u - gf_log[v]];
            for (unsigned b = 0; b < 256; b++)
                mul_table[r][d][b] = b ? gf_exp[gf_log[b] + gf_log[inv]] : 0;
        }
    }
    gf_ready = 1;
}

static unsigned char gf_mul(unsigned char a, unsigned char b)
{
    return a && b ? gf_exp[gf_log[a] + gf_log[b]] : 0;
}

static int cancelled(void)
{
    pthread_mutex_lock(&mu);
    int c = cancel_requested;
    pthread_mutex_unlock(&mu);
    return c;
}

static void progress_set(regen_state_t state, int error, uint64_t bytes, uint64_t total,
                         unsigned damaged)
{
    pthread_mutex_lock(&mu);
    progress.state = state;
    progress.error = error;
    progress.bytes = bytes;
    progress.total = total;
    progress.damaged = damaged;
    pthread_mutex_unlock(&mu);
}

static int read_full_at(int fd, void *buf, size_t n, uint64_t at)
{
    unsigned char *p = buf;
    while (n) {
        ssize_t r = pread(fd, p, n, (off_t)at);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return r == 0 ? (errno = EIO, -1) : -1;
        p += r; n -= (size_t)r; at += (uint64_t)r;
    }
    return 0;
}

static int write_full_at(int fd, const void *buf, size_t n, uint64_t at)
{
    const unsigned char *p = buf;
    while (n) {
        ssize_t w = pwrite(fd, p, n, (off_t)at);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return w == 0 ? (errno = EIO, -1) : -1;
        p += w; n -= (size_t)w; at += (uint64_t)w;
    }
    return 0;
}

static void make_header(unsigned char h[RG_HEADER], uint64_t size, uint32_t blocks,
                        uint32_t stripes, uint32_t meta_crc)
{
    memset(h, 0, RG_HEADER);
    put32(h, RG_MAGIC);
    put32(h + 4, RG_VERSION);
    put32(h + 8, RG_BLOCK);
    put32(h + 12, RG_DATA);
    put32(h + 16, RG_PARITY);
    put64(h + 24, size);
    put32(h + 32, blocks);
    put32(h + 36, stripes);
    uint64_t data_crc = RG_HEADER;
    uint64_t parity_crc = data_crc + (uint64_t)blocks * 4;
    uint64_t parity = parity_crc + (uint64_t)stripes * RG_PARITY * 4;
    put64(h + 40, data_crc);
    put64(h + 48, parity_crc);
    put64(h + 56, parity);
    put32(h + 64, meta_crc);
    put32(h + 68, 0);
    put32(h + 68, crc32(h, RG_HEADER));
}

static int parse_header(const unsigned char h[RG_HEADER], uint64_t side_size,
                        uint64_t *size, uint32_t *blocks, uint32_t *stripes,
                        uint64_t *data_crc, uint64_t *parity_crc, uint64_t *parity)
{
    unsigned char copy[RG_HEADER];
    memcpy(copy, h, sizeof copy);
    uint32_t got = get32(copy + 68);
    put32(copy + 68, 0);
    if (get32(copy) != RG_MAGIC || get32(copy + 4) != RG_VERSION ||
        get32(copy + 8) != RG_BLOCK || get32(copy + 12) != RG_DATA ||
        get32(copy + 16) != RG_PARITY || got != crc32(copy, sizeof copy)) return -1;
    *size = get64(copy + 24);
    *blocks = get32(copy + 32);
    *stripes = get32(copy + 36);
    *data_crc = get64(copy + 40);
    *parity_crc = get64(copy + 48);
    *parity = get64(copy + 56);
    uint64_t want_blocks = (*size + RG_BLOCK - 1) / RG_BLOCK;
    uint64_t want_stripes = (want_blocks + RG_DATA - 1) / RG_DATA;
    if (want_blocks != *blocks || want_stripes != *stripes ||
        *data_crc != RG_HEADER || *parity_crc != *data_crc + (uint64_t)*blocks * 4 ||
        *parity != *parity_crc + (uint64_t)*stripes * RG_PARITY * 4 ||
        *parity > UINT64_MAX - (uint64_t)*stripes * RG_PARITY * RG_BLOCK ||
        *parity + (uint64_t)*stripes * RG_PARITY * RG_BLOCK != side_size) return -1;
    return 0;
}

static int sync_parent(const char *path)
{
    char dir[LIB_PATH];
    if (strlen(path) >= sizeof dir) { errno = ENAMETOOLONG; return -1; }
    strcpy(dir, path);
    char *slash = strrchr(dir, '/');
    if (!slash) { errno = EINVAL; return -1; }
    if (slash == dir) slash[1] = '\0'; else *slash = '\0';
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    if (fd < 0) return -1;
    int rc = fsync(fd), e = errno;
    close(fd);
    errno = e;
    return rc;
}

static int make_side_path(char out[LIB_PATH], const char *suffix)
{
    if (snprintf(out, LIB_PATH, "%s%s", source, suffix) >= LIB_PATH) { errno = ENAMETOOLONG; return -1; }
    return 0;
}

static int metadata_crc(int fd, uint64_t start, uint64_t n, uint32_t *out)
{
    unsigned char buf[16384];
    uint32_t crc = 0xffffffffu;
    uint64_t done = 0;
    while (done < n) {
        if (cancelled()) { errno = ECANCELED; return -1; }
        size_t take = (size_t)(n - done > sizeof buf ? sizeof buf : n - done);
        if (read_full_at(fd, buf, take, start + done) != 0) return -1;
        crc = crc_update(crc, buf, take);
        done += take;
    }
    *out = ~crc;
    return 0;
}

static int protect_file(void)
{
    char side[LIB_PATH], tmp[LIB_PATH];
    if (make_side_path(side, ".v1regen") || make_side_path(tmp, ".v1regen.tmp")) return -1;
    int in = open(source, O_RDONLY | O_NOFOLLOW);
    if (in < 0) return -1;
    struct stat st, sst;
    if (fstat(in, &st) || !S_ISREG(st.st_mode) || st.st_size < 0) {
        int e = errno ? errno : EINVAL; close(in); errno = e; return -1;
    }
    if (lstat(side, &sst) == 0) { close(in); errno = EEXIST; return -1; }
    if (errno != ENOENT) { int e = errno; close(in); errno = e; return -1; }
    if (lstat(tmp, &sst) == 0) { close(in); errno = EEXIST; return -1; }
    if (errno != ENOENT) { int e = errno; close(in); errno = e; return -1; }
    uint64_t size = (uint64_t)st.st_size;
    uint64_t nb64 = (size + RG_BLOCK - 1) / RG_BLOCK;
    uint64_t ns64 = (nb64 + RG_DATA - 1) / RG_DATA;
    if (nb64 > UINT32_MAX || ns64 > UINT32_MAX) { close(in); errno = EFBIG; return -1; }
    uint32_t blocks = (uint32_t)nb64, stripes = (uint32_t)ns64;
    uint64_t data_crc = RG_HEADER, parity_crc = data_crc + (uint64_t)blocks * 4;
    uint64_t parity = parity_crc + (uint64_t)stripes * RG_PARITY * 4;
    if (parity > (uint64_t)INT64_MAX - (uint64_t)stripes * RG_PARITY * RG_BLOCK) {
        close(in); errno = EFBIG; return -1;
    }
    uint64_t total = parity + (uint64_t)stripes * RG_PARITY * RG_BLOCK;
    int out = open(tmp, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (out < 0) { close(in); return -1; }
    if (ftruncate(out, (off_t)total) != 0) goto error;
    unsigned char *data = calloc(RG_DATA, RG_BLOCK);
    unsigned char *par = calloc(RG_PARITY, RG_BLOCK);
    if (!data || !par) { free(data); free(par); errno = ENOMEM; goto error; }
    gf_init();
    uint64_t done = 0;
    for (uint32_t stripe = 0; stripe < stripes; stripe++) {
        if (cancelled()) { errno = ECANCELED; goto buffers_error; }
        for (uint32_t d = 0; d < RG_DATA; d++) {
            uint32_t block = stripe * RG_DATA + d;
            unsigned char *b = data + (size_t)d * RG_BLOCK;
            memset(b, 0, RG_BLOCK);
            if (block < blocks) {
                uint64_t at = (uint64_t)block * RG_BLOCK;
                size_t n = (size_t)(size - at > RG_BLOCK ? RG_BLOCK : size - at);
                if (read_full_at(in, b, n, at)) goto buffers_error;
                uint32_t c = crc32(b, RG_BLOCK);
                unsigned char cb[4]; put32(cb, c);
                if (write_full_at(out, cb, sizeof cb, data_crc + (uint64_t)block * 4)) goto buffers_error;
                done += n;
                progress_set(REGEN_RUNNING, 0, done, size, 0);
            }
        }
        for (uint32_t r = 0; r < RG_PARITY; r++) {
            if (cancelled()) { errno = ECANCELED; goto buffers_error; }
            unsigned char *p = par + (size_t)r * RG_BLOCK;
            memset(p, 0, RG_BLOCK);
            for (uint32_t d = 0; d < RG_DATA; d++) {
                if (stripe * RG_DATA + d >= blocks) break;
                const unsigned char *b = data + (size_t)d * RG_BLOCK;
                const unsigned char *tab = mul_table[r][d];
                for (size_t q = 0; q < RG_BLOCK; q++) p[q] ^= tab[b[q]];
            }
            uint64_t pi = (uint64_t)stripe * RG_PARITY + r;
            uint32_t c = crc32(p, RG_BLOCK);
            unsigned char cb[4]; put32(cb, c);
            if (write_full_at(out, cb, sizeof cb, parity_crc + pi * 4) ||
                write_full_at(out, p, RG_BLOCK, parity + pi * RG_BLOCK)) goto buffers_error;
            done += RG_BLOCK;
            progress_set(REGEN_RUNNING, 0, done, size + (uint64_t)stripes * RG_PARITY * RG_BLOCK, 0);
        }
    }
    uint32_t meta;
    if (metadata_crc(out, data_crc, parity - data_crc, &meta)) goto buffers_error;
    unsigned char h[RG_HEADER];
    make_header(h, size, blocks, stripes, meta);
    if (write_full_at(out, h, sizeof h, 0) || fsync(out)) goto buffers_error;
    if (fstat(in, &sst) || sst.st_size != st.st_size || sst.st_mtime != st.st_mtime) {
        errno = ESTALE; goto buffers_error;
    }
    free(data); free(par); close(in); close(out);
    if (rename(tmp, side) || sync_parent(side)) { int e = errno; unlink(tmp); errno = e; return -1; }
    return 0;
buffers_error:
    { int e = errno; free(data); free(par); close(in); close(out); unlink(tmp); errno = e; return -1; }
error:
    { int e = errno; close(in); close(out); unlink(tmp); errno = e; return -1; }
}

static int invert(unsigned char a[RG_PARITY][RG_PARITY], unsigned char inv[RG_PARITY][RG_PARITY],
                  unsigned n)
{
    unsigned char m[RG_PARITY][2 * RG_PARITY] = {{0}};
    for (unsigned r = 0; r < n; r++) {
        for (unsigned c = 0; c < n; c++) m[r][c] = a[r][c];
        m[r][n + r] = 1;
    }
    for (unsigned c = 0; c < n; c++) {
        unsigned pivot = c;
        while (pivot < n && !m[pivot][c]) pivot++;
        if (pivot == n) return -1;
        if (pivot != c) for (unsigned j = 0; j < 2 * n; j++) {
            unsigned char t = m[c][j]; m[c][j] = m[pivot][j]; m[pivot][j] = t;
        }
        unsigned char scale = gf_exp[255u - gf_log[m[c][c]]];
        for (unsigned j = 0; j < 2 * n; j++) m[c][j] = gf_mul(m[c][j], scale);
        for (unsigned r = 0; r < n; r++) if (r != c && m[r][c]) {
            unsigned char f = m[r][c];
            for (unsigned j = 0; j < 2 * n; j++) m[r][j] ^= gf_mul(f, m[c][j]);
        }
    }
    memset(inv, 0, RG_PARITY * RG_PARITY);
    for (unsigned r = 0; r < n; r++) for (unsigned c = 0; c < n; c++) inv[r][c] = m[r][n + c];
    return 0;
}

static int restore_file(void)
{
    char side[LIB_PATH], outpath[LIB_PATH], tmp[LIB_PATH];
    if (make_side_path(side, ".v1regen") || make_side_path(outpath, ".restored") ||
        make_side_path(tmp, ".restored.tmp")) return -1;
    int in = open(source, O_RDONLY | O_NOFOLLOW), sf = -1, out = -1;
    if (in < 0) return -1;
    sf = open(side, O_RDONLY | O_NOFOLLOW);
    if (sf < 0) { close(in); return -1; }
    struct stat st, ss, os;
    if (fstat(in, &st) || fstat(sf, &ss) || !S_ISREG(st.st_mode) || !S_ISREG(ss.st_mode)) goto error;
    if (lstat(outpath, &os) == 0 || errno != ENOENT) { errno = EEXIST; goto error; }
    unsigned char h[RG_HEADER];
    if (read_full_at(sf, h, sizeof h, 0)) goto error;
    uint64_t size, dcrc, pcrc, parity;
    uint32_t blocks, stripes;
    if (parse_header(h, (uint64_t)ss.st_size, &size, &blocks, &stripes, &dcrc, &pcrc, &parity) ||
        (uint64_t)st.st_size != size) { errno = EINVAL; goto error; }
    uint32_t meta;
    if (metadata_crc(sf, dcrc, parity - dcrc, &meta) || meta != get32(h + 64)) { errno = EIO; goto error; }
    out = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (out < 0) goto error;
    if (ftruncate(out, (off_t)size)) goto error;
    unsigned char *data = calloc(RG_DATA, RG_BLOCK);
    unsigned char *par = calloc(RG_PARITY, RG_BLOCK);
    unsigned char *rhs = calloc(RG_PARITY, RG_BLOCK);
    if (!data || !par || !rhs) { free(data); free(par); free(rhs); errno = ENOMEM; goto error; }
    unsigned char bad[RG_DATA], goodp[RG_PARITY], badidx[RG_PARITY], rows[RG_PARITY];
    unsigned total_bad = 0;
    gf_init();
    for (uint32_t stripe = 0; stripe < stripes; stripe++) {
        if (cancelled()) { errno = ECANCELED; goto restore_buffers_error; }
        unsigned nbad = 0;
        for (unsigned d = 0; d < RG_DATA; d++) {
            uint32_t block = stripe * RG_DATA + d;
            unsigned char *b = data + (size_t)d * RG_BLOCK;
            memset(b, 0, RG_BLOCK);
            if (block >= blocks) { bad[d] = 0; continue; }
            uint64_t at = (uint64_t)block * RG_BLOCK;
            size_t n = (size_t)(size - at > RG_BLOCK ? RG_BLOCK : size - at);
            if (read_full_at(in, b, n, at)) goto restore_buffers_error;
            unsigned char cb[4];
            if (read_full_at(sf, cb, sizeof cb, dcrc + (uint64_t)block * 4)) goto restore_buffers_error;
            bad[d] = crc32(b, RG_BLOCK) != get32(cb);
            if (bad[d]) badidx[nbad++] = (unsigned char)d;
            progress_set(REGEN_RUNNING, 0, at + n, size, total_bad + nbad);
        }
        if (nbad) {
            unsigned ngood = 0;
            for (unsigned r = 0; r < RG_PARITY; r++) {
                uint64_t pi = (uint64_t)stripe * RG_PARITY + r;
                unsigned char cb[4];
                if (read_full_at(sf, cb, sizeof cb, pcrc + pi * 4) ||
                    read_full_at(sf, par + (size_t)r * RG_BLOCK, RG_BLOCK, parity + pi * RG_BLOCK))
                    goto restore_buffers_error;
                goodp[r] = crc32(par + (size_t)r * RG_BLOCK, RG_BLOCK) == get32(cb);
                if (goodp[r] && ngood < nbad) rows[ngood++] = (unsigned char)r;
            }
            if (nbad > RG_PARITY || ngood < nbad) { errno = EIO; goto restore_buffers_error; }
            unsigned char a[RG_PARITY][RG_PARITY] = {{0}}, inv[RG_PARITY][RG_PARITY] = {{0}};
            for (unsigned r = 0; r < nbad; r++) for (unsigned j = 0; j < nbad; j++)
                a[r][j] = mul_table[rows[r]][badidx[j]][1]; /* coefficient for 1 */
            if (invert(a, inv, nbad)) { errno = EIO; goto restore_buffers_error; }
            for (unsigned r = 0; r < nbad; r++) {
                unsigned pr = rows[r];
                unsigned char *b = rhs + (size_t)r * RG_BLOCK;
                memcpy(b, par + (size_t)pr * RG_BLOCK, RG_BLOCK);
                for (unsigned d = 0; d < RG_DATA; d++) if (!bad[d] && stripe * RG_DATA + d < blocks) {
                    const unsigned char *db = data + (size_t)d * RG_BLOCK;
                    const unsigned char *tab = mul_table[pr][d];
                    for (size_t q = 0; q < RG_BLOCK; q++) b[q] ^= tab[db[q]];
                }
            }
            for (unsigned j = 0; j < nbad; j++) {
                unsigned char *dst = data + (size_t)badidx[j] * RG_BLOCK;
                memset(dst, 0, RG_BLOCK);
                for (unsigned r = 0; r < nbad; r++) {
                    const unsigned char *src = rhs + (size_t)r * RG_BLOCK;
                    unsigned char coef = inv[j][r];
                    for (size_t q = 0; q < RG_BLOCK; q++) dst[q] ^= gf_mul(coef, src[q]);
                }
            }
            total_bad += nbad;
        }
        for (unsigned d = 0; d < RG_DATA; d++) {
            uint32_t block = stripe * RG_DATA + d;
            if (block >= blocks) break;
            uint64_t at = (uint64_t)block * RG_BLOCK;
            size_t n = (size_t)(size - at > RG_BLOCK ? RG_BLOCK : size - at);
            if (write_full_at(out, data + (size_t)d * RG_BLOCK, n, at)) goto restore_buffers_error;
        }
        progress_set(REGEN_RUNNING, 0, (uint64_t)(stripe + 1) * RG_DATA * RG_BLOCK, size, total_bad);
    }
    if (fstat(in, &os) || os.st_size != st.st_size || os.st_mtime != st.st_mtime) {
        errno = ESTALE; goto restore_buffers_error;
    }
    free(data); free(par); free(rhs);
    if (total_bad == 0) { close(out); out = -1; unlink(tmp); close(in); close(sf); return 1; }
    if (fsync(out)) goto error;
    close(out); out = -1; close(in); in = -1; close(sf); sf = -1;
    if (rename(tmp, outpath) || sync_parent(outpath)) { int e = errno; unlink(tmp); errno = e; return -1; }
    pthread_mutex_lock(&mu); progress.damaged = total_bad; pthread_mutex_unlock(&mu);
    return 0;
restore_buffers_error:
    { int e = errno; free(data); free(par); free(rhs); errno = e; }
error:
    { int e = errno ? errno : EIO; if (in >= 0) close(in); if (sf >= 0) close(sf); if (out >= 0) close(out); unlink(tmp); errno = e; return -1; }
}

static void *run(void *unused)
{
    (void)unused;
#ifdef __linux__
    (void)setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
    int rc = mode == REGEN_PROTECT ? protect_file() : restore_file();
    int e = errno;
    if (cancelled()) progress_set(REGEN_CANCELLED, ECANCELED, 0, 0, 0);
    else {
        regen_progress_t p = regen_progress();
        if (rc < 0) progress_set(REGEN_ERROR, e, p.bytes, p.total, p.damaged);
        else if (rc == 1) progress_set(REGEN_VERIFIED, 0, p.total, p.total, 0);
        else progress_set(REGEN_DONE, 0, p.total, p.total, p.damaged);
    }
    return NULL;
}

int regen_start(regen_mode_t op, const char *path)
{
    if (!path || (op != REGEN_PROTECT && op != REGEN_RESTORE) || strlen(path) >= LIB_PATH)
        { errno = EINVAL; return -1; }
    pthread_mutex_lock(&mu);
    if (started && (progress.state == REGEN_RUNNING)) { pthread_mutex_unlock(&mu); errno = EBUSY; return -1; }
    int join_old = started;
    pthread_t old = worker;
    pthread_mutex_unlock(&mu);
    if (join_old) pthread_join(old, NULL);
    pthread_mutex_lock(&mu);
    started = 0;
    cancel_requested = 0;
    mode = op;
    snprintf(source, sizeof source, "%s", path);
    memset(&progress, 0, sizeof progress);
    progress.state = REGEN_RUNNING;
    int rc = pthread_create(&worker, NULL, run, NULL);
    if (rc != 0) {
        int e = rc; progress.state = REGEN_ERROR; progress.error = e;
        pthread_mutex_unlock(&mu); errno = e; return -1;
    }
    started = 1;
    pthread_mutex_unlock(&mu);
    return 0;
}

void regen_cancel(void)
{
    pthread_mutex_lock(&mu);
    if (progress.state == REGEN_RUNNING) cancel_requested = 1;
    pthread_mutex_unlock(&mu);
}

regen_progress_t regen_progress(void)
{
    pthread_mutex_lock(&mu);
    regen_progress_t p = progress;
    pthread_mutex_unlock(&mu);
    return p;
}
