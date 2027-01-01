#include "fileops.h"
#include "library.h"
#include "settings.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FO_DEPTH 24
#define FO_CHUNK 16384
#define FO_JOURNAL_MAGIC 0x314a4f46u
#define FO_JOURNAL_COPY 1u
#define FO_JOURNAL_ROLLBACK 2u

typedef struct { DIR *dir; char src[LIB_PATH], dst[LIB_PATH]; } level_t;
typedef struct {
    uint32_t magic, state, crc, reserved;
    char root[LIB_PATH], src[LIB_PATH], dst[LIB_PATH], stage[LIB_PATH];
} journal_t;

static struct {
    fo_progress_t p;
    level_t *levels;
    int depth, level_cap, in, out, comparing, resuming;
    int rollback_started;
    char partial[LIB_PATH], compare_src[LIB_PATH], compare_dst[LIB_PATH];
} job = {.in = -1, .out = -1};
static journal_t journal;
static int journal_loaded;

static int fail(int e) { errno = e; return -1; }
static int beneath(const char *root, const char *path)
{
    size_t n = strlen(root);
    return strncmp(root, path, n) == 0 && (path[n] == '\0' || path[n] == '/');
}

static int resolved(const char *path, char out[LIB_PATH])
{
    char *p = realpath(path, NULL);
    if (!p) return -1;
    if (strlen(p) >= LIB_PATH) { free(p); return fail(ENAMETOOLONG); }
    strcpy(out, p);
    free(p);
    return 0;
}

/* Resolve existing parents before allowing a write. Reject links as sources. */
static int check_parent(const char *root, const char *path)
{
    char base[LIB_PATH], parent[LIB_PATH], real[LIB_PATH];
    if (resolved(root, base)) return -1;
    if (strlen(path) >= sizeof parent) return fail(ENAMETOOLONG);
    strcpy(parent, path);
    char *slash = strrchr(parent, '/');
    if (!slash || !slash[1] || !strcmp(slash + 1, ".") || !strcmp(slash + 1, "..")) return fail(EINVAL);
    if (slash == parent) slash[1] = '\0'; else *slash = '\0';
    if (resolved(parent, real)) return -1;
    return beneath(base, real) ? 0 : fail(EPERM);
}

static int check_pair(const char *root, const char *src, const char *dst)
{
    char base[LIB_PATH], real[LIB_PATH], parent[LIB_PATH];
    struct stat st;
    if (resolved(root, base) || check_parent(root, src) || check_parent(root, dst)) return -1;
    if (lstat(src, &st) != 0 || resolved(src, real)) return -1;
    if (S_ISLNK(st.st_mode) || !beneath(base, real) || !strcmp(base, real)) return fail(EPERM);
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return fail(EINVAL);
    if (lstat(dst, &st) == 0) return fail(EEXIST);
    if (errno != ENOENT) return -1;
    if (strlen(dst) >= sizeof parent) return fail(ENAMETOOLONG);
    strcpy(parent, dst);
    char *slash = strrchr(parent, '/');
    if (!slash) return fail(EINVAL);
    if (slash == parent) slash[1] = '\0'; else *slash = '\0';
    char dest_parent[LIB_PATH];
    if (resolved(parent, dest_parent)) return -1;
    return beneath(real, dest_parent) ? fail(EINVAL) : 0;
}

static uint32_t crc32(const void *data, size_t n)
{
    const unsigned char *p = data;
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int b = 0; b < 8; b++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void journal_path(char out[LIB_PATH + 32])
{
    settings_path(out, LIB_PATH + 32, "filecopy");
}

static int sync_parent(const char *path)
{
    char dir[LIB_PATH];
    if (strlen(path) >= sizeof dir) return fail(ENAMETOOLONG);
    strcpy(dir, path);
    char *slash = strrchr(dir, '/');
    if (!slash) return fail(EINVAL);
    if (slash == dir) slash[1] = '\0'; else *slash = '\0';
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    if (fd < 0) return -1;
    int rc = fsync(fd), e = errno;
    close(fd);
    errno = e;
    return rc;
}

static int journal_save(void)
{
    char path[LIB_PATH + 32], tmp[LIB_PATH + 40];
    journal_path(path);
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return fail(ENAMETOOLONG);
    char dir[LIB_PATH + 32];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash) return fail(EINVAL);
    if (slash == dir) slash[1] = '\0'; else *slash = '\0';
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) return -1;
    journal.magic = FO_JOURNAL_MAGIC;
    journal.crc = 0;
    journal.crc = crc32(&journal, sizeof journal);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return -1;
    const unsigned char *p = (const unsigned char *)&journal;
    size_t left = sizeof journal;
    while (left) {
        ssize_t n = write(fd, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { int e = n < 0 ? errno : EIO; close(fd); unlink(tmp); return fail(e); }
        p += n;
        left -= (size_t)n;
    }
    int ok = fsync(fd) == 0;
    int e = errno;
    if (close(fd) != 0) ok = 0, e = errno;
    if (!ok || rename(tmp, path) != 0) { if (ok) e = errno; unlink(tmp); return fail(e); }
    journal_loaded = 1;
    if (sync_parent(path) != 0) return -1;
    return 0;
}

static void journal_clear(void)
{
    char path[LIB_PATH + 32];
    journal_path(path);
    if (unlink(path) == 0) (void)sync_parent(path);
    journal_loaded = 0;
    memset(&journal, 0, sizeof journal);
}

static int read_journal(void)
{
    char path[LIB_PATH + 32];
    journal_path(path);
    int fd = open(path, O_RDONLY);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    journal_t j;
    unsigned char *p = (unsigned char *)&j;
    size_t left = sizeof j;
    while (left) {
        ssize_t n = read(fd, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); return fail(EINVAL); }
        p += n;
        left -= (size_t)n;
    }
    unsigned char extra;
    ssize_t more = read(fd, &extra, 1);
    close(fd);
    uint32_t got = j.crc;
    j.crc = 0;
    if (more != 0 || j.magic != FO_JOURNAL_MAGIC ||
        (j.state != FO_JOURNAL_COPY && j.state != FO_JOURNAL_ROLLBACK) ||
        got != crc32(&j, sizeof j) || !memchr(j.root, 0, sizeof j.root) ||
        !memchr(j.src, 0, sizeof j.src) || !memchr(j.dst, 0, sizeof j.dst) ||
        !memchr(j.stage, 0, sizeof j.stage)) return fail(EINVAL);
    j.crc = got;
    journal = j;
    journal_loaded = 1;
    return 1;
}

int fo_init(const char *root)
{
    journal_loaded = 0;
    memset(&journal, 0, sizeof journal);
    int rc = read_journal();
    if (rc <= 0) return rc;
    char base[LIB_PATH], dst_parent[LIB_PATH], stage_parent[LIB_PATH];
    if (resolved(root, base) || strcmp(base, journal.root) ||
        !beneath(base, journal.src) || !beneath(base, journal.dst) || !beneath(base, journal.stage) ||
        !strcmp(journal.src, journal.dst) || !strcmp(journal.stage, journal.dst) ||
        check_parent(base, journal.dst) || check_parent(base, journal.stage)) {
        journal_loaded = 0;
        return fail(EINVAL);
    }
    strcpy(dst_parent, journal.dst);
    strcpy(stage_parent, journal.stage);
    char *a = strrchr(dst_parent, '/'), *b = strrchr(stage_parent, '/');
    if (!a || !b) { journal_loaded = 0; return fail(EINVAL); }
    *a = *b = '\0';
    if (strcmp(dst_parent, stage_parent)) { journal_loaded = 0; return fail(EINVAL); }
    return 1;
}

int fo_recovery_pending(void) { return journal_loaded; }
int fo_recovery_is_rollback(void) { return journal_loaded && journal.state == FO_JOURNAL_ROLLBACK; }

int fo_recovery_paths(char src[LIB_PATH], char dst[LIB_PATH])
{
    if (!journal_loaded) return fail(ENOENT);
    snprintf(src, LIB_PATH, "%s", journal.src);
    snprintf(dst, LIB_PATH, "%s", journal.dst);
    return 0;
}

int fo_move(const char *root, const char *src, const char *dst)
{
    if (check_pair(root, src, dst)) return -1;
    return rename(src, dst);
}

int fo_mkdir(const char *root, const char *path)
{
    if (check_parent(root, path)) return -1;
    return mkdir(path, 0755);
}

int fo_mkdirs(const char *root, const char *path)
{
    char p[LIB_PATH];
    size_t n = strlen(root), len = strlen(path);
    if (!beneath(root, path) || len >= sizeof p || n >= sizeof p) return fail(EINVAL);
    strcpy(p, path);
    for (char *s = p + n; ; s++) {
        if (*s && *s != '/') continue;
        char end = *s;
        *s = '\0';
        if (strlen(p) > n) {
            const char *part = strrchr(p, '/');
            struct stat st;
            if (!part || !part[1] || !strcmp(part + 1, ".") || !strcmp(part + 1, "..")) return fail(EINVAL);
            if (lstat(p, &st) != 0) {
                if (errno != ENOENT || fo_mkdir(root, p) != 0) return -1;
            } else if (!S_ISDIR(st.st_mode)) return fail(ENOTDIR);
        }
        *s = end;
        if (!end) break;
    }
    return 0;
}

static void close_file(void)
{
    if (job.in >= 0) close(job.in);
    if (job.out >= 0) close(job.out);
    job.in = job.out = -1;
    job.comparing = 0;
    job.partial[0] = '\0';
}

static void release_walk(void)
{
    while (job.depth) closedir(job.levels[--job.depth].dir);
    free(job.levels);
    job.levels = NULL;
    job.level_cap = 0;
}

static void finish(fo_state_t state, int error)
{
    close_file();
    release_walk();
    job.p.state = state;
    job.p.error = error;
}

static int push_dir(const char *src, const char *dst, int create)
{
    if (job.depth >= FO_DEPTH) return fail(ELOOP);
    if (job.depth == job.level_cap) {
        int cap = job.level_cap ? job.level_cap * 2 : 2;
        if (cap > FO_DEPTH) cap = FO_DEPTH;
        level_t *p = realloc(job.levels, (size_t)cap * sizeof *p);
        if (!p) return -1;
        job.levels = p;
        job.level_cap = cap;
    }
    if (create && mkdir(dst, 0755) != 0) return -1;
    DIR *d = opendir(src);
    if (!d) return -1;
    level_t *l = &job.levels[job.depth++];
    l->dir = d;
    strcpy(l->src, src);
    strcpy(l->dst, dst);
    return 0;
}

static int start_file_copy(const char *src, const char *dst, const struct stat *st)
{
    job.in = open(src, O_RDONLY | O_NOFOLLOW);
    if (job.in < 0) return -1;
    job.out = open(dst, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (job.out < 0) { int e = errno; close_file(); return fail(e); }
    snprintf(job.partial, sizeof job.partial, "%s", dst);
    job.p.file_bytes = 0;
    job.p.file_size = (uint64_t)st->st_size;
    job.comparing = 0;
    return 0;
}

static int enter(const char *src, const char *dst)
{
    struct stat st, out;
    if (lstat(src, &st) != 0) return -1;
    if (S_ISDIR(st.st_mode)) {
        int create = 1;
        if (lstat(dst, &out) == 0) {
            if (!job.resuming || !S_ISDIR(out.st_mode)) return fail(EEXIST);
            create = 0;
        } else if (errno != ENOENT) return -1;
        return push_dir(src, dst, create);
    }
    if (!S_ISREG(st.st_mode)) return fail(EINVAL);
    if (lstat(dst, &out) == 0) {
        if (!job.resuming || !S_ISREG(out.st_mode)) return fail(EEXIST);
        job.in = open(src, O_RDONLY | O_NOFOLLOW);
        if (job.in < 0) return -1;
        job.out = open(dst, O_RDONLY | O_NOFOLLOW);
        if (job.out < 0) { int e = errno; close_file(); return fail(e); }
        snprintf(job.compare_src, sizeof job.compare_src, "%s", src);
        snprintf(job.compare_dst, sizeof job.compare_dst, "%s", dst);
        job.p.file_bytes = 0;
        job.p.file_size = (uint64_t)st.st_size;
        job.comparing = 1;
        return 0;
    }
    if (errno != ENOENT) return -1;
    return start_file_copy(src, dst, &st);
}

static int save_new_journal(const char *root, const char *src, const char *dst)
{
    struct stat st;
    char base[LIB_PATH];
    if (strchr(src, '\n') || strchr(src, '\r') || strchr(dst, '\n') || strchr(dst, '\r')) return fail(EINVAL);
    if (resolved(root, base) || check_pair(root, src, dst)) return -1;
    if (strlen(dst) + 24 >= sizeof journal.stage) return fail(ENAMETOOLONG);
    memset(&journal, 0, sizeof journal);
    journal.state = FO_JOURNAL_COPY;
    strcpy(journal.root, base);
    strcpy(journal.src, src);
    strcpy(journal.dst, dst);
    unsigned salt = (unsigned)time(NULL) ^ (unsigned)getpid();
    const char *name = strrchr(dst, '/');
    if (!name) return fail(EINVAL);
    int parent_len = (int)(name - dst);
    name++;
    if (snprintf(journal.stage, sizeof journal.stage, "%.*s/.%s.v1copy-%08x",
                 parent_len, dst, name, salt) >= (int)sizeof journal.stage) return fail(ENAMETOOLONG);
    if (lstat(journal.stage, &st) == 0) return fail(EEXIST);
    if (errno != ENOENT) return -1;
    return journal_save();
}

static int start_transaction(int resuming)
{
    struct stat st;
    char base[LIB_PATH], real[LIB_PATH];
    if (!journal_loaded || resolved(journal.root, base) || strcmp(base, journal.root) ||
        check_parent(journal.root, journal.dst) || lstat(journal.src, &st) != 0 ||
        resolved(journal.src, real) || !beneath(base, real) || S_ISLNK(st.st_mode)) return fail(EINVAL);
    if (lstat(journal.dst, &st) == 0) return fail(EEXIST);
    if (errno != ENOENT) return -1;
    if (strlen(journal.src) >= LIB_PATH || strlen(journal.stage) >= LIB_PATH) return fail(ENAMETOOLONG);
    memset(&job, 0, sizeof job);
    job.in = job.out = -1;
    job.resuming = resuming;
    job.p.state = FO_COPYING;
    if (enter(journal.src, journal.stage) != 0) {
        int e = errno;
        finish(FO_ERROR, e);
        return fail(e);
    }
    return 0;
}

int fo_copy_begin(const char *root, const char *src, const char *dst)
{
    if (journal_loaded || job.p.state == FO_COPYING || job.p.state == FO_ROLLING_BACK) return fail(EBUSY);
    memset(&job, 0, sizeof job);
    job.in = job.out = -1;
    memset(&journal, 0, sizeof journal);
    if (save_new_journal(root, src, dst)) return -1;
    if (start_transaction(0)) return -1;
    return 0;
}

static int compare_tick(void)
{
    static unsigned char a[FO_CHUNK], b[FO_CHUNK];
    ssize_t na, nb;
    int read_error = 0;
    do { na = read(job.in, a, sizeof a); } while (na < 0 && errno == EINTR);
    if (na < 0) read_error = errno;
    do { nb = read(job.out, b, sizeof b); } while (nb < 0 && errno == EINTR);
    if (nb < 0 && !read_error) read_error = errno;
    if (read_error) { finish(FO_ERROR, read_error); return -1; }
    if (na == nb && (!na || memcmp(a, b, (size_t)na) == 0)) {
        job.p.file_bytes += (uint64_t)na;
        if (na) return 0;
        close_file();
        job.p.files++;
        job.p.bytes += job.p.file_size;
        return 1;
    }
    char src[LIB_PATH], dst[LIB_PATH];
    strcpy(src, job.compare_src);
    strcpy(dst, job.compare_dst);
    struct stat st;
    if (fstat(job.in, &st) != 0) { int e = errno; finish(FO_ERROR, e); return -1; }
    close_file();
    if (unlink(dst) != 0 || start_file_copy(src, dst, &st) != 0) {
        int e = errno;
        finish(FO_ERROR, e);
        return -1;
    }
    return 2;
}

static int sync_dir(DIR *dir)
{
    int fd = dirfd(dir);
    return fd < 0 ? -1 : fsync(fd);
}

static int commit(void)
{
    char base[LIB_PATH];
    if (resolved(journal.root, base) || check_parent(journal.root, journal.dst)) return -1;
    if (sync_parent(journal.stage) != 0) return -1;
    if (rename(journal.stage, journal.dst) != 0) return -1;
    if (sync_parent(journal.dst) != 0) return -1;
    journal_clear();
    finish(FO_DONE, 0);
    return 0;
}

static int cleanup_push(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlink(path);
    if (job.depth >= FO_DEPTH) return fail(ELOOP);
    if (job.depth == job.level_cap) {
        int cap = job.level_cap ? job.level_cap * 2 : 2;
        if (cap > FO_DEPTH) cap = FO_DEPTH;
        level_t *p = realloc(job.levels, (size_t)cap * sizeof *p);
        if (!p) return -1;
        job.levels = p;
        job.level_cap = cap;
    }
    DIR *d = opendir(path);
    if (!d) return -1;
    level_t *l = &job.levels[job.depth++];
    l->dir = d;
    snprintf(l->src, sizeof l->src, "%s", path);
    l->dst[0] = '\0';
    return 0;
}

static void rollback_tick(void)
{
    if (!job.rollback_started) {
        job.rollback_started = 1;
        if (cleanup_push(journal.stage) != 0) { int e = errno; finish(FO_ERROR, e); return; }
        if (!job.depth) { journal_clear(); finish(FO_ROLLED_BACK, 0); return; }
    }
    level_t *l = &job.levels[job.depth - 1];
    errno = 0;
    struct dirent *de = readdir(l->dir);
    if (de) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) return;
        char path[LIB_PATH];
        if (lib_join(path, sizeof path, l->src, de->d_name) || cleanup_push(path) != 0) {
            int e = errno ? errno : ENAMETOOLONG;
            finish(FO_ERROR, e);
        }
        return;
    }
    if (errno) { int e = errno; finish(FO_ERROR, e); return; }
    char path[LIB_PATH];
    strcpy(path, l->src);
    if (sync_dir(l->dir) != 0) { int e = errno; finish(FO_ERROR, e); return; }
    closedir(l->dir);
    job.depth--;
    if (rmdir(path) != 0) { int e = errno; finish(FO_ERROR, e); return; }
    if (!job.depth) {
        journal_clear();
        finish(FO_ROLLED_BACK, 0);
    }
}

void fo_copy_tick(void)
{
    static unsigned char buf[FO_CHUNK];
    if (job.p.state == FO_ROLLING_BACK) { rollback_tick(); return; }
    if (job.p.state != FO_COPYING) return;
    for (int work = 0; work < 8; work++) {
        if (job.comparing) {
            int r = compare_tick();
            if (r <= 0) return;
            if (r == 1) continue;
        }
        if (job.in >= 0) {
            ssize_t n = read(job.in, buf, sizeof buf);
            if (n < 0) { if (errno == EINTR) continue; int e = errno; finish(FO_ERROR, e); return; }
            if (!n) {
                if (fsync(job.out) != 0) { int e = errno; finish(FO_ERROR, e); return; }
                close_file();
                job.p.files++;
                if (!job.depth) { if (commit() != 0) { int e = errno; finish(FO_ERROR, e); } return; }
                continue;
            }
            for (ssize_t off = 0; off < n;) {
                ssize_t w = write(job.out, buf + off, (size_t)(n - off));
                if (w < 0 && errno == EINTR) continue;
                if (w <= 0) { int e = w < 0 ? errno : EIO; finish(FO_ERROR, e); return; }
                off += w;
            }
            job.p.bytes += (uint64_t)n;
            job.p.file_bytes += (uint64_t)n;
            return;
        }
        if (!job.depth) { if (commit() != 0) { int e = errno; finish(FO_ERROR, e); } return; }
        level_t *l = &job.levels[job.depth - 1];
        errno = 0;
        struct dirent *de = readdir(l->dir);
        if (!de) {
            if (errno) { int e = errno; finish(FO_ERROR, e); return; }
            if (sync_dir(l->dir) != 0) { int e = errno; finish(FO_ERROR, e); return; }
            closedir(l->dir);
            job.depth--;
            continue;
        }
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char src[LIB_PATH], dst[LIB_PATH];
        if (lib_join(src, sizeof src, l->src, de->d_name) || lib_join(dst, sizeof dst, l->dst, de->d_name)) {
            finish(FO_ERROR, ENAMETOOLONG); return;
        }
        if (enter(src, dst)) { int e = errno; finish(FO_ERROR, e); return; }
    }
}

void fo_copy_cancel(void)
{
    if (job.p.state == FO_COPYING) finish(FO_CANCELLED, ECANCELED);
}

int fo_recovery_resume(void)
{
    if (!journal_loaded || journal.state != FO_JOURNAL_COPY) return fail(ENOENT);
    struct stat st;
    if (lstat(journal.dst, &st) == 0) {
        if (lstat(journal.stage, &st) == 0) return fail(EEXIST);
        if (errno != ENOENT) return -1;
        journal_clear();
        memset(&job, 0, sizeof job);
        job.in = job.out = -1;
        job.p.state = FO_DONE;
        return 1;
    }
    if (errno != ENOENT) return -1;
    return start_transaction(1);
}

int fo_recovery_rollback(void)
{
    if (!journal_loaded) return fail(ENOENT);
    if (journal.state != FO_JOURNAL_ROLLBACK) {
        journal.state = FO_JOURNAL_ROLLBACK;
        if (journal_save() != 0) return -1;
    }
    memset(&job, 0, sizeof job);
    job.in = job.out = -1;
    job.p.state = FO_ROLLING_BACK;
    return 0;
}

fo_progress_t fo_progress(void) { return job.p; }
