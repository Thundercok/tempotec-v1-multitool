/* Album covers for Now Playing: the folder's cover file, decoded off the UI
 * thread and scaled to fit a box. Pixels are 0xRRGGBB, as in gfx. */
#ifndef PLAYER_COVER_H
#define PLAYER_COVER_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    uint32_t *px;     /* w * h, row by row */
} cover_img_t;

/* Decodes the file at path into out (malloc'd px), at least as large as
 * min_w x min_h where the image allows (a decoder may shrink by 1/2, 1/4,
 * 1/8 while staying above that). Returns 0, or -1 when the file can't be
 * read or decoded. */
typedef int (*cover_decoder_t)(const char *path, int min_w, int min_h, cover_img_t *out);
typedef int (*cover_mem_decoder_t)(const uint8_t *data, size_t size, int min_w, int min_h,
                                   cover_img_t *out);

/* The cover file in the folder of track_path: cover, folder, front, album,
 * albumart, albumartsmall (any case) with .jpg or .jpeg, in that order.
 * Returns 1 and the path in out, or 0. */
int cover_find(const char *track_path, char *out, size_t size);

/* Largest w x h with the image's shape that fits in box_w x box_h. */
void cover_fit(int src_w, int src_h, int box_w, int box_h, int *w, int *h);

/* Area-average shrink (or nearest-pixel growth) of src into dst_w x dst_h.
 * Integer only. dst must hold dst_w * dst_h pixels. */
void cover_scale(const uint32_t *src, int src_w, int src_h, uint32_t *dst, int dst_w, int dst_h);

void cover_free(cover_img_t *img);

/* Background loading. cover_want asks for the cover of track_path fitted
 * into box_w x box_h; a new ask replaces an older one. cover_poll returns 1
 * when a new result was taken (then cover_current gives it, or NULL when
 * the folder has no readable cover). */
void cover_set_decoder(cover_decoder_t d);
void cover_set_mem_decoder(cover_mem_decoder_t d);
void cover_want(const char *track_path, int box_w, int box_h);
int cover_poll(void);
const cover_img_t *cover_current(void);
enum { COVER_NONE, COVER_BAD, COVER_OK };
int cover_status(void);     /* of cover_current: no file, unreadable, shown */
int cover_busy(void);
void cover_wait(void);      /* tests, exit */
void cover_stop(void);

#endif
