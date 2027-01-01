/* Card file operations. Copies advance in bounded chunks from the UI loop. */
#ifndef PLAYER_FILEOPS_H
#define PLAYER_FILEOPS_H

#include <stdint.h>

#include "library.h"

typedef enum {
    FO_IDLE, FO_COPYING, FO_ROLLING_BACK, FO_DONE, FO_ROLLED_BACK, FO_ERROR, FO_CANCELLED
} fo_state_t;
typedef struct {
    fo_state_t state;
    int error;
    uint64_t bytes, file_bytes, file_size;
    unsigned files;
} fo_progress_t;

/* Paths must be on root. Existing destinations are never deliberately replaced.
 * Directory copies do not follow links. Files are copied into a hidden staging
 * path; only a complete copy is renamed to the destination. Cancel leaves a
 * recoverable transaction for the next launch. */
/* Load a saved transaction for this card root. Returns 1 if one is pending. */
int fo_init(const char *root);
int fo_recovery_pending(void);
int fo_recovery_is_rollback(void);
int fo_recovery_paths(char src[LIB_PATH], char dst[LIB_PATH]);
/* Start a pending copy or a chunked rollback. */
int fo_recovery_resume(void);
int fo_recovery_rollback(void);
int fo_copy_begin(const char *root, const char *src, const char *dst);
void fo_copy_tick(void);
void fo_copy_cancel(void);
fo_progress_t fo_progress(void);
int fo_move(const char *root, const char *src, const char *dst);
int fo_mkdir(const char *root, const char *path);
int fo_mkdirs(const char *root, const char *path);

#endif
