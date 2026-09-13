/* Names as they are typed on five keys: no accents, no capitals, no signs.
 * "Ngọt" is found with NGOT, and "Đen" is sorted at D. */
#ifndef FOLD_H
#define FOLD_H

#include <stddef.h>

/* The first letter of s without its accent, small; 0 for an empty name. */
int fold_first(const char *s);

/* Order of two names by their plain letters. Names that differ only in accents
 * stay apart: 0 only where strcasecmp says 0. */
int fold_cmp(const char *a, const char *b);

/* s as plain words with a space before each: "Don't Stop (24K)" is
 * " dont stop 24 k". So " st" is found at the start of a word only. */
void fold_words(char *out, size_t cap, const char *s);

#endif
