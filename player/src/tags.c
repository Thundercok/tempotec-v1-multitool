#include "tags.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_BLOCK (64 * 1024)     /* tag data larger than this is skipped */
#define MAX_ID3 (256 * 1024)
#define MAX_COVER (8 * 1024 * 1024)

/* Appends code point c to out as UTF-8, if it fits whole. Control
 * characters become spaces. */
/* keep_nl: '\n' stays and '\r' goes (lyrics); else control characters
 * become spaces. */
static void put_cp_nl(char *out, size_t size, size_t *n, unsigned c, int keep_newlines)
{
    unsigned char u[4];
    size_t k;
    if (c == '\r' && keep_newlines)
        return;
    if ((c < 32 && !(c == '\n' && keep_newlines)) || c == 127)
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

static void decode_text_nl(char *out, size_t size, const unsigned char *p, size_t len, int enc,
                           int nl);

/* Decodes an ID3 text payload (encoding byte already removed) into UTF-8. */
static void decode_text(char *out, size_t size, const unsigned char *p, size_t len, int enc)
{
    decode_text_nl(out, size, p, len, enc, 0);
}

static void decode_text_nl(char *out, size_t size, const unsigned char *p, size_t len, int enc,
                           int nl)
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
            put_cp_nl(out, size, &n, u, nl);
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
                put_cp_nl(out, size, &n, cp, nl);
                i += k;
            } else {
                put_cp_nl(out, size, &n, '?', nl);
                i++;
            }
        }
    } else {
        for (size_t i = 0; i < len && p[i]; i++)   /* ISO-8859-1 */
            put_cp_nl(out, size, &n, p[i], nl);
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

/* The 80 genres of ID3v1 (the original list; Winamp's additions are not read). */
static const char *const id3_genres[80] = {
    "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop",
    "Jazz", "Metal", "New Age", "Oldies", "Other", "Pop", "R&B", "Rap", "Reggae", "Rock",
    "Techno", "Industrial", "Alternative", "Ska", "Death Metal", "Pranks", "Soundtrack",
    "Euro-Techno", "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk", "Fusion", "Trance",
    "Classical", "Instrumental", "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise",
    "AlternRock", "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop",
    "Instrumental Rock", "Ethnic", "Gothic", "Darkwave", "Techno-Industrial", "Electronic",
    "Pop-Folk", "Eurodance", "Dream", "Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40",
    "Christian Rap", "Pop/Funk", "Jungle", "Native American", "Cabaret", "New Wave",
    "Psychadelic", "Rave", "Showtunes", "Trailer", "Lo-Fi", "Tribal", "Acid Punk",
    "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock"};

const char *id3_genre_name(int n)
{
    return n >= 0 && n < 80 ? id3_genres[n] : NULL;
}

/* TCON: "Rock", "(17)", "(17)Rock" or "17" (v2.4). Numbers become names;
 * one outside the list is left as it is. */
static void tcon_clean(char *g, size_t size)
{
    const char *p = g;
    int paren = *p == '(';
    if (paren)
        p++;
    if (*p < '0' || *p > '9')
        return;
    int n = 0;
    while (*p >= '0' && *p <= '9' && n < 1000)
        n = n * 10 + (*p++ - '0');
    if (paren && *p != ')')
        return;
    if (paren)
        p++;
    if (*p) {                               /* "(17)Rock": the text wins */
        memmove(g, p, strlen(p) + 1);
        return;
    }
    const char *name = id3_genre_name(n);
    if (name)
        snprintf(g, size, "%s", name);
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
    unsigned size = syncsafe(h + 6);           /* the whole tag, any size */

    /* Frames are read one at a time from the file: a big picture before the
     * title (some taggers write it first) is skipped, not read. Only text
     * frames up to MAX_ID3 are read. */
    size_t pos = 0;
    if (flags & 0x40 && size >= 4) {          /* extended header */
        unsigned char eb[4];
        if (fread(eb, 1, 4, f) != 4)
            return 0;
        unsigned ext = ver == 4 ? syncsafe(eb) : be32(eb) + 4;
        if (ext < 4)
            ext = 4;
        if (ext > size)
            ext = size;
        if (fseek(f, (long)(ext - 4), SEEK_CUR) != 0)
            return 0;
        pos = ext;
    }
    int found = 0;
    unsigned char *body = NULL;
    while (pos + 10 <= size) {
        unsigned char id[10];
        if (fread(id, 1, 10, f) != 10 || id[0] == 0)
            break;                              /* end of file, or padding */
        unsigned fsz = ver == 4 ? syncsafe(id + 4) : be32(id + 4);
        if (fsz == 0 || fsz > size - pos - 10)      /* no wrap on 32-bit size_t */
            break;
        pos += 10 + fsz;
        int wanted = id[0] == 'T' && fsz <= MAX_ID3;
        if (!wanted) {
            if (fseek(f, (long)fsz, SEEK_CUR) != 0)
                break;
            continue;
        }
        free(body);
        body = malloc(fsz);
        if (!body || fread(body, 1, fsz, f) != fsz)
            break;
        char *dst = NULL;
        if (memcmp(id, "TIT2", 4) == 0)
            dst = t->title;
        else if (memcmp(id, "TPE1", 4) == 0)
            dst = t->artist;
        else if (memcmp(id, "TALB", 4) == 0)
            dst = t->album;
        else if (memcmp(id, "TPE2", 4) == 0)
            dst = t->albumartist;
        else if (memcmp(id, "TCON", 4) == 0)
            dst = t->genre;
        if (dst && fsz > 1) {
            decode_text(dst, TAG_MAX, body + 1, fsz - 1, body[0]);
            if (dst == t->genre)
                tcon_clean(t->genre, TAG_MAX);
            else if (dst != t->albumartist)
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
    }
    free(body);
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
    if (id3_genre_name(b[127]))
        snprintf(t->genre, TAG_MAX, "%s", id3_genre_name(b[127]));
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
                        } else if (clen > 12 && strncasecmp(c, "ALBUMARTIST=", 12) == 0) {
                            decode_text(t->albumartist, TAG_MAX, (const unsigned char *)c + 12, clen - 12, 3);
                        } else if (clen > 13 && strncasecmp(c, "ALBUM ARTIST=", 13) == 0) {
                            decode_text(t->albumartist, TAG_MAX, (const unsigned char *)c + 13, clen - 13, 3);
                        } else if (clen > 6 && strncasecmp(c, "GENRE=", 6) == 0) {
                            if (!t->genre[0])   /* the first of several */
                                decode_text(t->genre, TAG_MAX, (const unsigned char *)c + 6, clen - 6, 3);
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
    t->albumartist[0] = '\0';
    t->genre[0] = '\0';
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

/* ---- lyrics ---- */

static int flac_lyrics(FILE *f, char *out, unsigned size)
{
    unsigned char magic[4];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "fLaC", 4) != 0)
        return 0;
    for (;;) {
        unsigned char hdr[4];
        if (fread(hdr, 1, 4, f) != 4)
            return 0;
        int last = hdr[0] & 0x80, type = hdr[0] & 0x7F;
        unsigned len = (unsigned)hdr[1] << 16 | (unsigned)hdr[2] << 8 | hdr[3];
        if (type == 4 && len <= 4 * MAX_BLOCK) {
            unsigned char *b = malloc(len ? len : 1);
            if (!b || fread(b, 1, len, f) != len) {
                free(b);
                return 0;
            }
            int got = 0;
            size_t pos = len >= 4 ? 4 + (size_t)le32(b) : len;
            if (pos + 4 <= len) {
                unsigned count = le32(b + pos);
                pos += 4;
                for (unsigned i = 0; i < count && pos + 4 <= len && !got; i++) {
                    unsigned clen = le32(b + pos);
                    pos += 4;
                    if (clen > len - pos)
                        break;
                    const char *c = (const char *)b + pos;
                    size_t k = clen > 7 && strncasecmp(c, "LYRICS=", 7) == 0 ? 7
                             : clen > 15 && strncasecmp(c, "UNSYNCEDLYRICS=", 15) == 0 ? 15 : 0;
                    if (k) {
                        decode_text_nl(out, size, (const unsigned char *)c + k, clen - k, 3, 1);
                        got = out[0] != '\0';
                    }
                    pos += clen;
                }
            }
            free(b);
            return got;
        }
        if (fseek(f, (long)len, SEEK_CUR) != 0 || last)
            return 0;
    }
}

static int id3_lyrics(FILE *f, char *out, unsigned size)
{
    unsigned char h[10];
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3) != 0 || (h[3] != 3 && h[3] != 4))
        return 0;
    int ver = h[3];
    unsigned tsize = syncsafe(h + 6);
    /* Frame by frame from the file, as in id3v2(): a big picture first is
     * skipped, not read. */
    size_t pos = 0;
    if (h[5] & 0x40 && tsize >= 4) {
        unsigned char eb[4];
        if (fread(eb, 1, 4, f) != 4)
            return 0;
        unsigned ext = ver == 4 ? syncsafe(eb) : be32(eb) + 4;
        if (ext < 4)
            ext = 4;
        if (ext > tsize)
            ext = tsize;
        if (fseek(f, (long)(ext - 4), SEEK_CUR) != 0)
            return 0;
        pos = ext;
    }
    int got = 0, from_txxx = 0;
    unsigned char *body = NULL;
    while (!got && pos + 10 <= tsize) {
        unsigned char fh[10];
        if (fread(fh, 1, 10, f) != 10 || fh[0] == 0)
            break;
        unsigned fsz = ver == 4 ? syncsafe(fh + 4) : be32(fh + 4);
        if (fsz == 0 || fsz > tsize - pos - 10)     /* no wrap on 32-bit size_t */
            break;
        pos += 10 + fsz;
        int is_uslt = memcmp(fh, "USLT", 4) == 0, is_txxx = memcmp(fh, "TXXX", 4) == 0;
        if (!(is_uslt || is_txxx) || fsz > MAX_ID3) {
            if (fseek(f, (long)fsz, SEEK_CUR) != 0)
                break;
            continue;
        }
        free(body);
        body = malloc(fsz);
        if (!body || fread(body, 1, fsz, f) != fsz)
            break;
        if (is_uslt && fsz > 5) {
            /* encoding, language (3), descriptor + NUL (two for UTF-16), text */
            int enc = body[0], wide = enc == 1 || enc == 2;
            size_t d = 4;
            while (d + wide < fsz && (body[d] || (wide && body[d + 1])))
                d += wide ? 2 : 1;
            size_t v = d + (wide ? 2 : 1);
            if (v < fsz) {
                decode_text_nl(out, size, body + v, fsz - v, enc, 1);
                got = out[0] != '\0';
            }
        } else if (is_txxx && fsz > 2 && !from_txxx) {
            /* TXXX:LYRICS (foobar2000, ffmpeg's USLT name); a USLT frame
             * later in the tag still wins. */
            int enc = body[0], wide = enc == 1 || enc == 2;
            size_t d = 1;
            while (d + wide < fsz && (body[d] || (wide && body[d + 1])))
                d += wide ? 2 : 1;
            char desc[24];
            decode_text(desc, sizeof desc, body + 1, d - 1, enc);
            size_t v = d + (wide ? 2 : 1);
            if (v < fsz && (strcasecmp(desc, "LYRICS") == 0 || strcasecmp(desc, "UNSYNCEDLYRICS") == 0 ||
                            strcasecmp(desc, "USLT") == 0)) {
                decode_text_nl(out, size, body + v, fsz - v, enc, 1);
                from_txxx = out[0] != '\0';
            }
        }
    }
    free(body);
    return got || from_txxx;
}

int tags_lyrics(const char *path, char *out, unsigned size)
{
    if (!size)
        return 0;
    out[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned char magic[4] = {0};
    size_t n = fread(magic, 1, 4, f);
    rewind(f);
    int got = n == 4 && memcmp(magic, "fLaC", 4) == 0 ? flac_lyrics(f, out, size)
                                                      : id3_lyrics(f, out, size);
    fclose(f);
    return got ? (int)strlen(out) : 0;
}

/* ---- embedded cover ---- */

static int read_be32(FILE *f, unsigned *out)
{
    unsigned char b[4];
    if (fread(b, 1, 4, f) != 4)
        return 0;
    *out = be32(b);
    return 1;
}

static int flac_cover(FILE *f, unsigned char **out_data, unsigned *out_size)
{
    unsigned char magic[4];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "fLaC", 4) != 0)
        return 0;
    unsigned char *best = NULL;
    unsigned best_size = 0;
    for (;;) {
        unsigned char hdr[4];
        if (fread(hdr, 1, 4, f) != 4)
            break;
        int last = hdr[0] & 0x80, type = hdr[0] & 0x7F;
        unsigned len = (unsigned)hdr[1] << 16 | (unsigned)hdr[2] << 8 | hdr[3];
        if (type == 6 && len >= 32 && len <= MAX_COVER) {
            long start = ftell(f);
            unsigned pic_type = 0, mime_len = 0, desc_len = 0, data_len = 0;
            int ok = read_be32(f, &pic_type) && read_be32(f, &mime_len);
            if (ok && mime_len <= 256 && 8 + mime_len + 24 <= len) {
                char mime[257];
                if (fread(mime, 1, mime_len, f) == mime_len) {
                    mime[mime_len] = '\0';
                    if (strcmp(mime, "-->") != 0 && read_be32(f, &desc_len) &&
                        desc_len <= len - 8 - mime_len - 24 &&
                        fseek(f, (long)desc_len + 16, SEEK_CUR) == 0 &&
                        read_be32(f, &data_len) && data_len > 0 &&
                        data_len <= MAX_COVER &&
                        data_len <= len - 8 - mime_len - 24 - desc_len) {
                        unsigned char *buf = malloc(data_len);
                        if (buf && fread(buf, 1, data_len, f) == data_len) {
                            if (pic_type == 3) {
                                free(best);
                                *out_data = buf;
                                *out_size = data_len;
                                return 1;
                            }
                            if (!best) {
                                best = buf;
                                best_size = data_len;
                                buf = NULL;
                            }
                        }
                        free(buf);
                    }
                }
            }
            if (start < 0 || fseek(f, start + (long)len, SEEK_SET) != 0)
                break;
        } else if (fseek(f, (long)len, SEEK_CUR) != 0) {
            break;
        }
        if (last)
            break;
    }
    if (best) {
        *out_data = best;
        *out_size = best_size;
        return 1;
    }
    return 0;
}

static int id3_cover(FILE *f, unsigned char **out_data, unsigned *out_size)
{
    unsigned char h[10];
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3) != 0 || (h[3] != 3 && h[3] != 4))
        return 0;
    int ver = h[3];
    unsigned tsize = syncsafe(h + 6);
    size_t pos = 0;
    if (h[5] & 0x40 && tsize >= 4) {
        unsigned char extb[4];
        if (fread(extb, 1, 4, f) != 4)
            return 0;
        unsigned ext = ver == 4 ? syncsafe(extb) : be32(extb) + 4;
        if (ext < 4)
            ext = 4;
        if (ext > tsize)
            ext = tsize;
        if (fseek(f, (long)(ext - 4), SEEK_CUR) != 0)
            return 0;
        pos = ext;
    }
    unsigned char *best = NULL;
    unsigned best_size = 0;
    while (pos + 10 <= tsize) {
        unsigned char fh[10];
        if (fread(fh, 1, 10, f) != 10 || fh[0] == 0)
            break;
        unsigned fsz = ver == 4 ? syncsafe(fh + 4) : be32(fh + 4);
        if (fsz == 0 || fsz > tsize - pos - 10)     /* no wrap on 32-bit size_t */
            break;
        if (memcmp(fh, "APIC", 4) == 0 && fsz > 4 && fsz <= MAX_COVER) {
            unsigned char *buf = malloc(fsz);
            if (!buf || fread(buf, 1, fsz, f) != fsz) {
                free(buf);
                break;
            }
            int enc = buf[0], wide = enc == 1 || enc == 2;
            size_t p = 1;
            while (p < fsz && buf[p] != '\0')
                p++;
            int is_url = (p - 1 == 3 && memcmp(buf + 1, "-->", 3) == 0);
            if (p + 2 < fsz && !is_url) {
                p++; /* skip MIME NUL */
                unsigned pic_type = buf[p++];
                while (p + wide < fsz && (buf[p] || (wide && buf[p + 1])))
                    p += wide ? 2 : 1;
                p += wide ? 2 : 1;
                if (p < fsz && (pic_type == 3 || !best)) {
                    /* reuse the frame buffer: no second copy of a big cover */
                    unsigned dlen = (unsigned)(fsz - p);
                    memmove(buf, buf + p, dlen);
                    unsigned char *pic = realloc(buf, dlen);
                    if (pic)
                        buf = pic;
                    if (pic_type == 3) {
                        free(best);
                        *out_data = buf;
                        *out_size = dlen;
                        return 1;
                    }
                    best = buf;
                    best_size = dlen;
                    buf = NULL;
                }
            }
            free(buf);
        } else if (fseek(f, (long)fsz, SEEK_CUR) != 0) {
            break;
        }
        pos += 10 + fsz;
    }
    if (best) {
        *out_data = best;
        *out_size = best_size;
        return 1;
    }
    return 0;
}

int tags_cover(const char *path, unsigned char **out_data, unsigned *out_size)
{
    if (!out_data || !out_size)
        return 0;
    *out_data = NULL;
    *out_size = 0;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned char magic[4] = {0};
    size_t n = fread(magic, 1, 4, f);
    rewind(f);
    int got = n == 4 && memcmp(magic, "fLaC", 4) == 0 ? flac_cover(f, out_data, out_size)
                                                      : id3_cover(f, out_data, out_size);
    fclose(f);
    return got ? 1 : 0;
}
