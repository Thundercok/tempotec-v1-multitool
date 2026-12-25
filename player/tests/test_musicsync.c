/* Host test for musicsync.c: a stand-in v1-sync is told to stop before the
 * card is unmounted, and none can start while the player holds the lock. */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "musicsync.h"
#include "sync_stub.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static long ms_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Like the shell: TERM waits until the running command has ended. Tells
 * through `out` whether TERM was already there by then. */
static void shell_like(const char *root, int out)
{
    sigset_t term, got;
    sigemptyset(&term);
    sigaddset(&term, SIGTERM);
    if (sync_stub_lock(root) < 0)
        _exit(9);
    pid_t kid = fork();
    if (kid == 0) {
        signal(SIGTERM, SIG_DFL);
        alarm(30);
        for (;;)
            pause();
    }
    sigprocmask(SIG_BLOCK, &term, NULL);
    (void)!write(out, &kid, sizeof kid);
    waitpid(kid, NULL, 0);
    sigpending(&got);
    char c = sigismember(&got, SIGTERM) ? 'y' : 'n';
    (void)!write(out, &c, 1);
    _exit(2);
}

int main(void)
{
    char root[] = "/tmp/test_musicsync.XXXXXX", mark[1200], cmd[1300];
    if (!mkdtemp(root))
        return 1;
    snprintf(mark, sizeof mark, "%s/card-open", root);

    /* No /run at all: nothing to stop, nothing to hold. */
    int fd = 7;
    check(musicsync_stop(root, 300, &fd) == 0 && fd == -1, "no /run: nothing to do");

    sync_stub_tree(root);
    long t0 = ms_now();
    check(musicsync_stop(root, 3000, &fd) == 0 && fd >= 0 && ms_now() - t0 < 500,
          "no sync running: no wait, the lock is ours");
    check(fcntl(fd, F_GETFD) & FD_CLOEXEC, "tools the player starts do not get the lock");
    check(sync_stub_lock(root) < 0, "no sync can start while the player holds it");
    musicsync_release(&fd);
    check(fd == -1, "released");
    int again = sync_stub_lock(root);
    check(again >= 0, "after that a sync can start");
    close(again);

    pid_t pid = sync_stub_start(root, mark, 0);
    check(pid > 0 && access(mark, F_OK) == 0, "a sync runs with the card open");
    t0 = ms_now();
    check(musicsync_stop(root, 3000, &fd) == 0 && fd >= 0, "it stops, and the lock is ours");
    check(access(mark, F_OK) != 0 && ms_now() - t0 < 1000, "it let go of the card, quickly");
    check(sync_stub_end(pid) == 2, "it ended by its own exit, not killed");
    musicsync_release(&fd);

    /* The script must have its TERM before the command it waits for dies:
     * otherwise it takes a cut-off checksum for a damaged file. */
    int p[2];
    char seen = '?';
    pid_t kid = 0;
    check(pipe(p) == 0, "pipe");
    pid = fork();
    if (pid == 0)
        shell_like(root, p[1]);
    close(p[1]);
    check(read(p[0], &kid, sizeof kid) == (ssize_t)sizeof kid, "a script waits for its command");
    sync_stub_proc(root, pid, getpid());
    sync_stub_proc(root, kid, pid);
    check(musicsync_stop(root, 3000, &fd) == 0 && fd >= 0, "script and command both stop");
    check(read(p[0], &seen, 1) == 1 && seen == 'y', "the script was told first");
    check(sync_stub_end(pid) == 2, "the script ended by itself");
    close(p[0]);
    musicsync_release(&fd);

    /* One that ignores TERM is killed: its unfinished copy goes on next time. */
    pid = sync_stub_start(root, mark, 1);
    t0 = ms_now();
    check(pid > 0 && musicsync_stop(root, 400, &fd) == 0 && fd >= 0, "one that ignores TERM is ended too");
    check(ms_now() - t0 >= 400 && ms_now() - t0 < 1500, "after the wait it was given");
    check(sync_stub_end(pid) == 128 + SIGKILL, "by KILL");
    musicsync_release(&fd);

    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    (void)!system(cmd);
    printf(fails ? "FAILED (%d)\n" : "musicsync: all checks OK\n", fails);
    return fails ? 1 : 0;
}
