#include "guest.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#include "proc.h"

int guest_run(char *const argv[], const char *log, const char *watch, int (*tick)(void))
{
    struct stat was, st;
    int seen = watch && stat(watch, &was) == 0;
    if (access(argv[0], X_OK) != 0)
        return GUEST_FAILED;
    pid_t pid = fork();
    if (pid < 0)
        return GUEST_FAILED;
    if (pid == 0) {
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);      /* no screen for two when the player goes */
#endif
        setsid();
        int in = open("/dev/null", O_RDONLY), out = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        dup2(in, 0);
        dup2(out >= 0 ? out : in, 1);
        dup2(out >= 0 ? out : in, 2);
        proc_close_from3();
        for (int i = 1; i < 32; i++)
            signal(i, SIG_DFL);
        int o = open("/proc/self/oom_score_adj", O_WRONLY);
        if (o >= 0) {
            if (write(o, "1000", 4) != 4) {}
            close(o);
        }
        execv(argv[0], argv);
        _exit(127);
    }
    int end = 0, code = 0, asked = 0;
    for (;;) {
        pid_t r = waitpid(pid, &code, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR))
            break;
        if (!end && tick && tick())
            end = GUEST_STOPPED;
        if (!end && seen && stat(watch, &st) == 0 && (st.st_ino != was.st_ino || st.st_mtime != was.st_mtime))
            end = GUEST_NEWER;
        if (end) {                             /* asked nicely, a second later not */
            kill(-pid, asked++ < 20 ? SIGTERM : SIGKILL);
        }
        usleep(50000);
    }
    kill(-pid, SIGKILL);                       /* what it left behind */
    if (end)
        return end;
    if (WIFSIGNALED(code))
        return -100 - WTERMSIG(code);
    return WEXITSTATUS(code) == 127 ? GUEST_FAILED : WEXITSTATUS(code);
}

const char *guest_why(int rc)
{
    static char s[48];
    if (rc == GUEST_FAILED)
        return "It did not start";
    if (rc == GUEST_STOPPED)
        return "Stopped";
    if (!GUEST_CRASH(rc)) {
        snprintf(s, sizeof s, rc ? "Ended with code %d" : "Ended", rc);
        return s;
    }
    switch (-100 - rc) {
    case SIGSEGV:
    case SIGBUS: return "It used memory not its own";
    case SIGABRT: return "It gave up (abort)";
    case SIGFPE: return "It divided by zero";
    case SIGILL: return "Not for this processor";
    case SIGKILL: return "Out of memory, or killed";
    default: snprintf(s, sizeof s, "Killed by signal %d", -100 - rc); return s;
    }
}

int doom_check(const char *bin, const char *wad, char *why, size_t cap)
{
    char id[4] = "";
    if (access(bin, X_OK) != 0) {
        snprintf(why, cap, "Doom is not installed");
        return -1;
    }
    FILE *f = fopen(wad, "rb");
    if (!f) {
        snprintf(why, cap, "Put doom1.wad in the card's doom folder");
        return -1;
    }
    size_t n = fread(id, 1, 4, f);
    fclose(f);
    if (n != 4 || memcmp(id, "IWAD", 4) != 0) {
        snprintf(why, cap, "doom1.wad is damaged");
        return -1;
    }
    return 0;
}
