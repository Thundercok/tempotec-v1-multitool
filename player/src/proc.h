/* Child processes that do not keep the player's files.
 *
 * A program the player starts (bt-dac.sh and the bluealsa daemons it leaves
 * behind, wpa_supplicant -B, bluetoothctl, v1-usbdisk) gets a copy of every
 * descriptor the player holds: the song on the card, the cast socket, the key
 * devices. A daemon that keeps the card file open makes USB storage fail with
 * "card still busy", and a kept socket stops a restarted player from binding.
 * Header only, so every spawner can use it without a new object file. */
#ifndef PLAYER_PROC_H
#define PLAYER_PROC_H

#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* In the child, after its dup2()s: everything above stderr goes. */
static inline void proc_close_from3(void)
{
    long max = sysconf(_SC_OPEN_MAX);
    if (max < 0 || max > 4096)
        max = 4096;
    for (int fd = 3; fd < (int)max; fd++)
        close(fd);
}

/* system(), without passing the player's descriptors on. The exit status as
 * system() gives it, -1 if it could not run. */
static inline int proc_system(const char *cmd)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        proc_close_from3();
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return st;
}

#endif
