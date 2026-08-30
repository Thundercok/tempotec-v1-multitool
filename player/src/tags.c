#include "tags.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_BLOCK (64 * 1024)     /* tag data larger than this is skipped */
#define MAX_ID3 (256 * 1024)

/* Appends one character to out, keeping it printable ASCII or '?'. */
static void put_char(char *out, size_t size, size_t *n, unsigned c)
{
    if (*n + 1 >= size)
        return;
    out[(*n)++] = (c >= 32 && c <= 126) ? (char)c : '?';
    out[*n] = '\0';
}

/* Decodes an ID3 text payload (encoding byte already removed). */
static void decode_text(char *out, size_t size, const unsigned char *p, size_t len, int enc)
{
    size_t n = 0;
    out[0] = '\0';
    if (enc == 1 || enc == 2) {
        int be = enc == 2;
        if (enc == 1 && len >= 2) {
            if (p[0] == 0xFE && p[1] == 0xFF) { be = 1; p += 2; len -= 2; }
            else if (p[0] == 0xFF && p[1] == 0xFE) { be = 0; p += 2; len -= 2; }
        }
        for (size_t i = 0; i + 1 < len; i += 2) {
            unsigned u = be ? (p[i] << 8 | p[i + 1]) : (p[i + 1] << 8 | p[i]);
            if (u == 0)
                break;
            put_char(out, size, &n, u < 128 ? u : '?');
        }
    } else {
        /* 0 = ISO-8859-1, 3 = UTF-8. Bytes >= 128 are one character each in
         * Latin-1; in UTF-8 a sequence is one character, so skip its tail. */
        int utf8 = enc == 3;
        for (size_t i = 0; i < len; i++) {
            unsigned c = p[i];
            if (c == 0)
                break;
            if (c < 128) {
                put_char(out, size, &n, c);
            } else if (utf8) {
                if (c >= 0xC0)
                    put_char(out, size, &n, '?');
                /* continuation bytes 0x80..0xBF add nothing */
            } else {
                put_char(out, size, &n, '?');
            }
        }
    }
    /* Trim trailing spaces. */
    while (n > 0 && out[n - 1] == ' ')
        out[--n] = '\0';
}

static unsigned syncsafe(const unsigned char *p)
{
    return (unsigned)(p[0] & 0x7F) << 21 | (unsigned)(p[1] & 0x7F) << 14 |
           (unsigned)(p[2] & 0x7F) << 7 | (unsigned)(p[3] & 0x7F);
}

static unsigned be32(const unsigned char *p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

static unsigned le32(const unsigned char *p)
{
    return (unsigned)p[3] << 24 | (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0];
}

static int id3v2(FILE *f, tags_t *t)
{
    unsigned char h[10];
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3) != 0)
        return 0;
    int ver = h[3];
    if (ver != 3 && ver != 4)
        return 0;
    int flags = h[5];
    unsigned size = syncsafe(h + 6);
    if (size > MAX_ID3)
        size = MAX_ID3;
    unsigned char *buf = malloc(size ? size : 1);
    if (!buf || fread(buf, 1, size, f) != size) {
        free(buf);
        return 0;
    }

    size_t pos = 0;
    if (flags & 0x40 && size >= 4) {          /* extended header */
        unsigned ext = ver == 4 ? syncsafe(buf) : be32(buf) + 4;
        pos = ext < size ? ext : size;
    }
    int found = 0;
    while (pos + 10 <= size) {
        if (buf[pos] == 0)
            break;                              /* padding */
        unsigned fsz = ver == 4 ? syncsafe(buf + pos + 4) : be32(buf + pos + 4);
        if (fsz == 0 || pos + 10 + fsz > size)
            break;
        const unsigned char *id = buf + pos;
        const unsigned char *body = buf + pos + 10;
        char *dst = NULL;
        if (memcmp(id, "TIT2", 4) == 0)
            dst = t->title;
        else if (memcmp(id, "TPE1", 4) == 0)
            dst = t->artist;
        if (dst && fsz > 1) {
            decode_text(dst, TAG_MAX, body + 1, fsz - 1, body[0]);
            found |= dst[0] != '\0';
        }
        pos += 10 + fsz;
    }
    free(buf);
    return found;
}

static int id3v1(FILE *f, tags_t *t)
{
    unsigned char b[128];
    if (fseek(f, -128L, SEEK_END) != 0 || fread(b, 1, 128, f) != 128)
        return 0;
    if (memcmp(b, "TAG", 3) != 0)
        return 0;
    decode_text(t->title, TAG_MAX, b + 3, 30, 0);
    decode_text(t->artist, TAG_MAX, b + 33, 30, 0);
    return t->title[0] || t->artist[0];
}

static int flac_tags(FILE *f, tags_t *t)
{
    unsigned char magic[4];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "fLaC", 4) != 0)
        return 0;
    int found = 0;
    for (;;) {
        unsigned char hdr[4];
        if (fread(hdr, 1, 4, f) != 4)
            break;
        int last = hdr[0] & 0x80;
        int type = hdr[0] & 0x7F;
        unsigned len = (unsigned)hdr[1] << 16 | (unsigned)hdr[2] << 8 | hdr[3];
        if (type == 4 && len <= MAX_BLOCK) {
            unsigned char *b = malloc(len ? len : 1);
            if (!b || fread(b, 1, len, f) != len) {
                free(b);
                break;
            }
            size_t pos = 0;
            if (len >= 4) {
                unsigned vlen = le32(b);
                pos = 4 + vlen;
                if (pos + 4 <= len) {
                    unsigned count = le32(b + pos);
                    pos += 4;
                    for (unsigned i = 0; i < count && pos + 4 <= len; i++) {
                        unsigned clen = le32(b + pos);
                        pos += 4;
                        if (clen > len - pos)
                            break;
                        const char *c = (const char *)b + pos;
                        if (clen > 6 && strncasecmp(c, "TITLE=", 6) == 0) {
                            decode_text(t->title, TAG_MAX, (const unsigned char *)c + 6, clen - 6, 3);
                            found |= t->title[0] != '\0';
                        } else if (clen > 7 && strncasecmp(c, "ARTIST=", 7) == 0) {
                            decode_text(t->artist, TAG_MAX, (const unsigned char *)c + 7, clen - 7, 3);
                            found |= t->artist[0] != '\0';
                        }
                        pos += clen;
                    }
                }
            }
            free(b);
        } else if (fseek(f, (long)len, SEEK_CUR) != 0) {
            break;
        }
        if (last)
            break;
    }
    return found;
}

int tags_read(const char *path, tags_t *t)
{
    t->title[0] = '\0';
    t->artist[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned char magic[4] = {0};
    size_t n = fread(magic, 1, 4, f);
    int found = 0;
    rewind(f);
    if (n == 4 && memcmp(magic, "fLaC", 4) == 0) {
        found = flac_tags(f, t);
    } else {
        found = id3v2(f, t);
        if (!found) {
            rewind(f);
            found = id3v1(f, t);
        }
    }
    fclose(f);
    return found ? 1 : 0;
}
