/* Minimal integer-only PNG decoder for album covers. */
#ifndef PLAYER_PNG_H
#define PLAYER_PNG_H

#include <stddef.h>
#include <stdint.h>

#include "cover.h"

/* Decodes a PNG from memory into out (0xRRGGBB). min_w/min_h are ignored
 * (kept to match cover_mem_decoder_t). Returns 0 on success, -1 on error. */
int png_decode(const uint8_t *data, size_t size, int min_w, int min_h, cover_img_t *out);

/* Decodes a PNG from file; matches cover_decoder_t (0 or -1). */
int png_decode_file(const char *path, int min_w, int min_h, cover_img_t *out);

#endif
