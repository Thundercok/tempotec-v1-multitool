#include "fold.h"

#include <string.h>
#include <strings.h>

/* The plain letter under an accented one, '.' where there is none: U+00C0 to
 * U+024F (Latin of Europe, and the Vietnamese letters with a horn), and U+1E00
 * to U+1EFF (Vietnamese with a tone). */
static const char low_tab[] =
    "aaaaaaaceeeeiiiidnooooo.ouuuuytsaaaaaaaceeeeiiiidnooooo.ouuuuyty"
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii..jjkk.llllll."
    ".llnnnnnn...oooooooorrrrrrsssssssstttt..uuuuuuuuuuuuwwyyyzzzzzz."
    "................................oo.............uu..............."
    ".............aaiioouuuuuuuuuu.aaaa....ggkkoooo..j...gg..nnaa...."
    "aaaaeeeeiiiioooorrrruuuusstt..hh......aaeeooooooooyy............"
    "................";
static const char viet_tab[] =
    "aabbbbbbccddddddddddeeeeeeeeeeffgghhhhhhhhhhiiiikkkkkkllllllllmm"
    "mmmmnnnnnnnnoooooooopppprrrrrrrrssssssssssttttttttuuuuuuuuuuvvvv"
    "wwwwwwwwwwxxxxyyzzzzzzhtwy......aaaaaaaaaaaaaaaaaaaaaaaaeeeeeeee"
    "eeeeeeeeiiiioooooooooooooooooooooooouuuuuuuuuuuuuuyyyyyyyy......";

static unsigned next_code(const unsigned char **p)
{
    const unsigned char *s = *p;
    unsigned c = *s++;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n)
        c &= 0x3Fu >> n;
    for (; n && (*s & 0xC0) == 0x80; n--)
        c = c << 6 | (*s++ & 0x3Fu);
    *p = s;
    return c;
}

/* The next letter without its accent and small, 0 at the end. An accent that
 * is a letter of its own (names from a Mac) is passed over. */
static unsigned next_plain(const unsigned char **p)
{
    while (**p) {
        unsigned c = next_code(p);
        if (c >= 'A' && c <= 'Z')
            return c + 32;
        if (c < 0x80)
            return c;
        if (c >= 0x300 && c <= 0x36F)
            continue;
        char b = c >= 0xC0 && c < 0x250 ? low_tab[c - 0xC0]
               : c >= 0x1E00 && c < 0x1F00 ? viet_tab[c - 0x1E00] : '.';
        return b != '.' ? (unsigned char)b : c;
    }
    return 0;
}

int fold_first(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    return (int)next_plain(&p);
}

int fold_cmp(const char *a, const char *b)
{
    const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
    for (;;) {
        unsigned x = next_plain(&p), y = next_plain(&q);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            return strcasecmp(a, b);
    }
}

/* Signs over U+007F that part two words: quotes, dashes, brackets. */
static int is_sign(unsigned c)
{
    return (c >= 0x80 && c < 0xC0) || (c >= 0x2000 && c < 0x2070) || (c >= 0x3000 && c < 0x3040) ||
           (c >= 0xFF00 && c < 0xFF10);
}

void fold_words(char *out, size_t cap, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t n = 0;
    int kind = 0;               /* of the letter before: 1 a-z, 2 digit, 3 no key has it */
    unsigned c;
    while ((c = next_plain(&p)) != 0 && n + 3 < cap) {
        if (c == '\'' || c == '`' || c == 0x2019 || c == 0x2018)
            continue;                   /* "Don't" is typed DONT */
        int k = c >= '0' && c <= '9' ? 2 : c >= 'a' && c <= 'z' ? 1 : c >= 0x80 && !is_sign(c) ? 3 : 0;
        if (k && k != kind)
            out[n++] = ' ';
        if (k)
            out[n++] = c < 0x80 ? (char)c : '?';
        kind = k;
    }
    out[n] = '\0';
}
