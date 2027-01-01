/* Offline Reed–Solomon protection for one regular file. */
#ifndef PLAYER_REGEN_H
#define PLAYER_REGEN_H

#include <stdint.h>

typedef enum { REGEN_IDLE, REGEN_RUNNING, REGEN_DONE, REGEN_VERIFIED,
               REGEN_ERROR, REGEN_CANCELLED } regen_state_t;
typedef enum { REGEN_PROTECT, REGEN_RESTORE } regen_mode_t;
typedef struct {
    regen_state_t state;
    int error;
    uint64_t bytes, total;
    unsigned damaged;
} regen_progress_t;

/* Protect creates `<path>.v1regen`. Restore verifies and repairs into
 * `<path>.restored`; it never overwrites the source. Both run off the UI thread. */
int regen_start(regen_mode_t mode, const char *path);
void regen_cancel(void);
regen_progress_t regen_progress(void);

#endif
