/* Baseline JPEG decoder for album covers. Integer only (the V1 has no FPU).
 * Reads baseline and extended sequential Huffman JPEGs, 8-bit, grey or
 * YCbCr with sampling 1x1 or 2x1/1x2/2x2 luma, restart markers. Progressive,
 * arithmetic, lossless and 12-bit files are refused. */
#ifndef PLAYER_JPEG_H
#define PLAYER_JPEG_H

#include <stddef.h>
#include <stdint.h>

#include "cover.h"

#define JPEG_MAX_SIDE 4096           /* refuse larger images */
#define JPEG_MAX_FILE (8 << 20)      /* refuse larger files */
#define JPEG_MAX_OUT (1 << 20)       /* output pixels after the shrink (4 MB) */

enum {
    JPEG_OK = 0,
    JPEG_EBADDATA = -1,              /* not a JPEG, or broken */
    JPEG_EUNSUPPORTED = -2,          /* progressive, 12-bit, CMYK, ... */
    JPEG_ENOMEM = -3,
};

/* Decodes to 0xRRGGBB pixels shrunk by 1, 2, 4 or 8: the largest shrink
 * that keeps the image at least min_w x min_h (1 when min is 0). */
int jpeg_decode(const uint8_t *data, size_t size, int min_w, int min_h, cover_img_t *out);
/* The same from a file; matches cover_decoder_t (0 or -1). */
int jpeg_decode_file(const char *path, int min_w, int min_h, cover_img_t *out);
/* Last error of jpeg_decode_file, as one of the JPEG_E values. */
int jpeg_last_error(void);

#endif
