/* The Wi-Fi music sync (/usr/bin/v1-sync, docs/music-sync.md) and USB
 * storage: the sync may have a file open on the card, which would block the
 * unmount. The script holds MUSICSYNC_LOCK while it runs, and so do the
 * commands it starts (they inherit the open file). */
#ifndef PLAYER_MUSICSYNC_H
#define PLAYER_MUSICSYNC_H

#define MUSICSYNC_LOCK "/run/v1-sync.lock"

/* Ends a running sync and waits up to wait_ms for it; what is left then is
 * killed. An unfinished copy stays on the card and goes on next time.
 * Returns 0 when none runs any more, with the lock in *lock_fd so that none
 * can start until musicsync_release (-1 there when the lock file cannot be
 * opened). Returns -1 when one is still there. root: "" on the V1. */
int musicsync_stop(const char *root, int wait_ms, int *lock_fd);
void musicsync_release(int *lock_fd);

#endif
