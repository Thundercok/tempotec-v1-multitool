#include "musicsync.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "usbplug.h"

#define MAX_HOLDERS 32      /* the script, its subshells and commands */
#define KILL_WAIT_MS 500    /* after KILL */

typedef struct {
    int pid, ppid;
} holder_t;

static long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* 1 if the process has the lock file open. */
static int has_open(const char *root, const char *pid, const struct stat *lock)
{
    char p[512];
    snprintf(p, sizeof p, "%s/proc/%s/fd", root, pid);
    DIR *d = opendir(p);
    if (!d)
        return 0;
    int hit = 0;
    struct dirent *e;
    while (!hit && (e = readdir(d)) != NULL) {
        struct stat st;
        if (!isdigit((unsigned char)e->d_name[0]))
            continue;
        snprintf(p, sizeof p, "%s/proc/%s/fd/%s", root, pid, e->d_name);
        hit = stat(p, &st) == 0 && st.st_dev == lock->st_dev && st.st_ino == lock->st_ino;
    }
    closedir(d);
    return hit;
}

static int find_holders(const char *root, int lock_fd, holder_t *h)
{
    char p[512], line[256];
    struct stat lock;
    snprintf(p, sizeof p, "%s/proc", root);
    DIR *d = fstat(lock_fd, &lock) == 0 ? opendir(p) : NULL;
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while (n < MAX_HOLDERS && (e = readdir(d)) != NULL) {
        int pid = atoi(e->d_name), ppid = 0;
        if (pid <= 1 || pid == (int)getpid() || !has_open(root, e->d_name, &lock))
            continue;
        snprintf(p, sizeof p, "%s/proc/%s/stat", root, e->d_name);
        FILE *f = fopen(p, "r");
        if (f) {
            char comm[32];
            int got;
            if (!fgets(line, sizeof line, f) ||
                usbplug_parse_procstat(line, &got, comm, sizeof comm, &ppid) != 0)
                ppid = 0;
            fclose(f);
        }
        h[n++] = (holder_t){pid, ppid};
    }
    closedir(d);
    return n;
}

/* Parents first. A shell acts on TERM when the command it waits for ends; if
 * that command died before the shell had its TERM, the script would go on
 * with half a checksum and throw a good copy away as damaged. */
static void signal_holders(const char *root, int lock_fd, int sig)
{
    holder_t h[MAX_HOLDERS];
    int left = find_holders(root, lock_fd, h), told = 1;
    while (left > 0 && told) {
        told = 0;
        for (int i = 0; i < left;) {
            int parent_waits = 0;
            for (int j = 0; j < left; j++)
                parent_waits |= h[j].pid == h[i].ppid;
            if (parent_waits) {
                i++;
                continue;
            }
            kill((pid_t)h[i].pid, sig);
            h[i] = h[--left];
            told = 1;
        }
    }
}

/* Tries to take the lock until `until`. 0 when it is ours. */
static int wait_lock(int fd, long until)
{
    while (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (mono_ms() >= until)
            return -1;
        struct timespec nap = {0, 20 * 1000000L};
        nanosleep(&nap, NULL);
    }
    return 0;
}

int musicsync_stop(const char *root, int wait_ms, int *lock_fd)
{
    char p[512];
    *lock_fd = -1;
    snprintf(p, sizeof p, "%s" MUSICSYNC_LOCK, root);
    int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0)
        return 0;
    long t0 = mono_ms();
    if (wait_lock(fd, t0) != 0) {
        /* TERM a second time halfway, for a command that started just after
         * the first look. Not sooner: the script's own clean-up runs then. */
        signal_holders(root, fd, SIGTERM);
        if (wait_lock(fd, t0 + wait_ms / 2) != 0) {
            signal_holders(root, fd, SIGTERM);
            if (wait_lock(fd, t0 + wait_ms) != 0) {
                signal_holders(root, fd, SIGKILL);
                if (wait_lock(fd, mono_ms() + KILL_WAIT_MS) != 0) {
                    close(fd);
                    return -1;
                }
            }
        }
    }
    *lock_fd = fd;
    return 0;
}

void musicsync_release(int *lock_fd)
{
    if (*lock_fd >= 0)
        close(*lock_fd);
    *lock_fd = -1;
}
