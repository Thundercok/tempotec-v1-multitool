#include "tags.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_BLOCK (64 * 1024)     /* tag data larger than this is skipped */
#define MAX_ID3 (256 * 1024)

/* Appends code point c to out as UTF-8, if it fits whole. Control
 * characters become spaces. */
static void put_cp(char *out, size_t size, size_t *n, unsigned c)
{
    unsigned char u[4];
    size_t k;
    if (c < 32 || c == 127)
        c = ' ';
    if (c >= 0xD800 && c <= 0xDFFF)
        c = '?';
    if (c < 0x80) { u[0] = (unsigned char)c; k = 1; }
    else if (c < 0x800) { u[0] = 0xC0 | c >> 6; u[1] = 0x80 | (c & 0x3F); k = 2; }
    else if (c < 0x10000) { u[0] = 0xE0 | c >> 12; u[1] = 0x80 | ((c >> 6) & 0x3F); u[2] = 0x80 | (c & 0x3F); k = 3; }
    else if (c < 0x110000) { u[0] = 0xF0 | c >> 18; u[1] = 0x80 | ((c >> 12) & 0x3F); u[2] = 0x80 | ((c >> 6) & 0x3F); u[3] = 0x80 | (c & 0x3F); k = 4; }
    else { u[0] = '?'; k = 1; }
    if (*n + k + 1 > size)
        return;
    memcpy(out + *n, u, k);
    *n += k;
    out[*n] = '\0';
}

/* Decodes an ID3 text payload (encoding byte already removed) into UTF-8. */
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
            if (u >= 0xD800 && u <= 0xDBFF && i + 3 < len) {   /* surrogate pair */
                unsigned lo = be ? (p[i + 2] << 8 | p[i + 3]) : (p[i + 3] << 8 | p[i + 2]);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    i += 2;
                }
            }
            put_cp(out, size, &n, u);
        }
    } else if (enc == 3) {
        /* UTF-8: copy valid sequences, '?' for broken bytes. */
        size_t i = 0;
        while (i < len && p[i]) {
            unsigned c = p[i], k = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 :
                                               (c & 0xF8) == 0xF0 ? 4 : 0;
            unsigned cp = k == 1 ? c : k == 2 ? (c & 0x1F) : k == 3 ? (c & 0x0F) : (c & 0x07);
            int ok = k > 0 && i + k <= len;
            for (unsigned j = 1; ok && j < k; j++) {
                if ((p[i + j] & 0xC0) != 0x80)
                    ok = 0;
                else
                    cp = cp << 6 | (p[i + j] & 0x3F);
            }
            if (ok) {
                put_cp(out, size, &n, cp);
                i += k;
            } else {
                put_cp(out, size, &n, '?');
                i++;
            }
        }
    } else {
        for (size_t i = 0; i < len && p[i]; i++)   /* ISO-8859-1 */
            put_cp(out, size, &n, p[i]);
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

/* "3", "03", "3/12": the leading number, 0 if none. */
static int lead_number(const unsigned char *p, size_t len)
{
    size_t i = 0;
    while (i < len && p[i] == ' ')
        i++;
    int n = 0;
    for (; i < len && p[i] >= '0' && p[i] <= '9' && n < 100000; i++)
        n = n * 10 + (p[i] - '0');
    return n;
}

/* "REPLAYGAIN_TRACK_GAIN" / "REPLAYGAIN_ALBUM_GAIN" with a value like
 * "-6.54 dB": stored in hundredths of a dB. Other keys are ignored. */
static void rg_tag(tags_t *t, const char *key, const char *val)
{
    int album;
    if (strcasecmp(key, "REPLAYGAIN_TRACK_GAIN") == 0)
        album = 0;
    else if (strcasecmp(key, "REPLAYGAIN_ALBUM_GAIN") == 0)
        album = 1;
    else
        return;
    char *end;
    double db = strtod(val, &end);
    if (end == val || db < -60 || db > 60)
        return;
    int v = (int)(db * 100 + (db < 0 ? -0.5 : 0.5));
    if (album) {
        t->rg_album = v;
        t->has_rg_album = 1;
    } else {
        t->rg_track = v;
        t->has_rg_track = 1;
    }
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
        else if (memcmp(id, "TALB", 4) == 0)
            dst = t->album;
        if (dst && fsz > 1) {
            decode_text(dst, TAG_MAX, body + 1, fsz - 1, body[0]);
            found |= dst[0] != '\0';
        } else if ((memcmp(id, "TRCK", 4) == 0 || memcmp(id, "TPOS", 4) == 0) && fsz > 1) {
            char num[16];
            decode_text(num, sizeof num, body + 1, fsz - 1, body[0]);
            int v = lead_number((const unsigned char *)num, strlen(num));
            if (id[1] == 'R')
                t->track = v;
            else
                t->disc = v;
        } else if (memcmp(id, "TXXX", 4) == 0 && fsz > 2) {
            /* encoding, description, NUL (two for UTF-16), value */
            int enc = body[0], wide = enc == 1 || enc == 2;
            size_t d = 1;
            while (d + wide < fsz && (body[d] || (wide && body[d + 1])))
                d += wide ? 2 : 1;
            if (d + wide < fsz) {
                char key[64], val[32];
                decode_text(key, sizeof key, body + 1, d - 1, enc);
                size_t v = d + (wide ? 2 : 1);
                decode_text(val, sizeof val, body + v, fsz - v, enc);
                rg_tag(t, key, val);
            }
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
    decode_text(t->album, TAG_MAX, b + 63, 30, 0);
    if (b[125] == 0 && b[126] != 0)
        t->track = b[126];   /* ID3v1.1 */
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
                        } else if (clen > 6 && strncasecmp(c, "ALBUM=", 6) == 0) {
                            decode_text(t->album, TAG_MAX, (const unsigned char *)c + 6, clen - 6, 3);
                        } else if (clen > 12 && strncasecmp(c, "TRACKNUMBER=", 12) == 0) {
                            t->track = lead_number((const unsigned char *)c + 12, clen - 12);
                        } else if (clen > 11 && strncasecmp(c, "DISCNUMBER=", 11) == 0) {
                            t->disc = lead_number((const unsigned char *)c + 11, clen - 11);
                        } else if (clen > 22 && clen < 64 && strncasecmp(c, "REPLAYGAIN_", 11) == 0) {
                            char kv[64];
                            memcpy(kv, c, clen);
                            kv[clen] = '\0';
                            char *eq = strchr(kv, '=');
                            if (eq) {
                                *eq = '\0';
                                rg_tag(t, kv, eq + 1);
                            }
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
    t->album[0] = '\0';
    t->track = t->disc = 0;
    t->rg_track = t->rg_album = t->has_rg_track = t->has_rg_album = 0;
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
