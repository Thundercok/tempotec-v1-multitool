/* A stand-in v1-sync for tests: a process that holds the lock file of a fake
 * root, as the script's `exec 9> /run/v1-sync.lock; flock -n 9` does. Where
 * the host has no /proc (macOS), a fake one with the real pid is written. */
#ifndef TESTS_SYNC_STUB_H
#define TESTS_SYNC_STUB_H

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define SYNC_STUB_LOCK "/run/v1-sync.lock"

static char sync_stub_mark[1200];

static void sync_stub_term(int sig)
{
    (void)sig;
    unlink(sync_stub_mark);   /* the script lets go of the card */
    _exit(2);
}

static void sync_stub_tree(const char *root)
{
    char p[1200];
    mkdir(root, 0755);
    snprintf(p, sizeof p, "%s/run", root);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/proc", root);
    if (access("/proc/self/fd", F_OK) == 0)
        (void)!symlink("/proc", p);
    else
        mkdir(p, 0755);
}

/* The fake /proc entry of `pid`; nothing where /proc is real. */
static void sync_stub_proc(const char *root, pid_t pid, pid_t parent)
{
    char p[1300], lock[1200];
    if (access("/proc/self/fd", F_OK) == 0)
        return;
    snprintf(p, sizeof p, "%s/proc/%d", root, (int)pid);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/proc/%d/fd", root, (int)pid);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/proc/%d/fd/9", root, (int)pid);
    snprintf(lock, sizeof lock, "%s" SYNC_STUB_LOCK, root);
    (void)!symlink(lock, p);
    snprintf(p, sizeof p, "%s/proc/%d/stat", root, (int)pid);
    FILE *f = fopen(p, "w");
    if (f) {
        fprintf(f, "%d (v1-sync) S %d 1 1 0 -1\n", (int)pid, (int)parent);
        fclose(f);
    }
}

/* Opens and locks the file as the script does. */
static int sync_stub_lock(const char *root)
{
    char lock[1200];
    snprintf(lock, sizeof lock, "%s" SYNC_STUB_LOCK, root);
    int fd = open(lock, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0 ? fd : -1;
}

/* Starts it; `mark` exists while it has the card open. deaf: ignores TERM.
 * Returns once it holds the lock. */
static pid_t sync_stub_start(const char *root, const char *mark, int deaf)
{
    int up[2];
    char c = 0;
    if (pipe(up) != 0)
        return -1;
    snprintf(sync_stub_mark, sizeof sync_stub_mark, "%s", mark);
    pid_t pid = fork();
    if (pid == 0) {
        close(up[0]);
        signal(SIGTERM, deaf ? SIG_IGN : sync_stub_term);
        int m = open(sync_stub_mark, O_WRONLY | O_CREAT, 0644);
        if (m >= 0)
            close(m);
        c = sync_stub_lock(root) >= 0;
        (void)!write(up[1], &c, 1);
        close(up[1]);
        alarm(30);   /* never outlives a failed test */
        for (;;)
            pause();
    }
    close(up[1]);
    if (read(up[0], &c, 1) != 1)
        c = 0;
    close(up[0]);
    sync_stub_proc(root, pid, getpid());
    return c ? pid : -1;
}

/* Exit status of a stand-in that should have ended; 128+N for signal N. It
 * is killed (999) if it still runs. */
static int sync_stub_end(pid_t pid)
{
    int st = 0;
    for (int i = 0; i < 50; i++) {
        if (waitpid(pid, &st, WNOHANG) == pid)
            return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
        usleep(10000);
    }
    kill(pid, SIGKILL);
    waitpid(pid, &st, 0);
    return 999;
}

#endif
