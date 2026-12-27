/* proc.h: what the player starts does not keep the player's descriptors
 * (a daemon holding the card file makes USB storage fail as "busy"). */
#include "proc.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

int main(void)
{
    int fd = open("/dev/null", O_RDONLY);   /* stands in for the song on the card */
    char cmd[96];
    snprintf(cmd, sizeof cmd, "[ -e /proc/self/fd/%d ]", fd);
    if (access("/proc/self/fd", F_OK) != 0) {
        printf("PASS skipped: no /proc here\n");
        return 0;
    }
    int with_system = system(cmd);
    check(fd >= 3 && WIFEXITED(with_system) && WEXITSTATUS(with_system) == 0,
          "control: system() passes the descriptor on");
    int with_proc = proc_system(cmd);
    check(WIFEXITED(with_proc) && WEXITSTATUS(with_proc) == 1, "proc_system() does not");
    int rc = proc_system("exit 3");
    check(WIFEXITED(rc) && WEXITSTATUS(rc) == 3, "proc_system() gives the exit status as system() does");

    pid_t p = fork();
    if (p == 0) {
        proc_close_from3();
        _exit(fcntl(fd, F_GETFD) == -1 ? 0 : 1);
    }
    int st = 0;
    waitpid(p, &st, 0);
    check(WIFEXITED(st) && WEXITSTATUS(st) == 0, "proc_close_from3() closes the rest in a child");
    check(fcntl(fd, F_GETFD) != -1, "the parent keeps its own");
    return fails != 0;
}
