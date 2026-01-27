/* The one translation unit that compiles the vendored single-file libraries.
 * Other files include the headers without the implementation macros. */
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
