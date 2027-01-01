#include "decode.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include <sys/types.h>

#include "dr_flac.h"
#include "minimp3.h"

#define IN_CHUNK (16 * 1024)   /* MP3 bytes read from the file at a time */
#define IN_KEEP  (4 * 1024)    /* refill when fewer bytes than this remain */

struct dec {
    int is_flac;
    unsigned rate, channels;

    /* WAV / AIFF: raw PCM read straight from the file */
    int raw;
    unsigned raw_bps;             /* bytes per sample: 1, 2, 3 or 4 */
    int raw_be, raw_float, raw_u8;
    off_t raw_start;              /* first byte of sample data */
    unsigned long long raw_frames, raw_pos;

    /* FLAC */
    drflac *flac;

    /* MP3 */
    FILE *fp;
    mp3dec_t mp3;
    uint8_t *in;          /* IN_CHUNK bytes */
    size_t in_len, in_pos;
    int in_eof;
    int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; /* one decoded frame */
    size_t pcm_len;       /* int16 values in pcm */
    size_t pcm_pos;       /* next int16 to hand out */
    off_t data_start;     /* first byte after the ID3v2 tag */
    off_t file_size;
    unsigned kbps;        /* bitrate of the first frame; length and seek estimate */
};

static int refill(dec_t *d)
{
    if (d->in_eof || d->in_len - d->in_pos >= IN_KEEP)
        return 0;
    size_t left = d->in_len - d->in_pos;
    memmove(d->in, d->in + d->in_pos, left);
    d->in_pos = 0;
    d->in_len = left;
    size_t got = fread(d->in + left, 1, IN_CHUNK - left, d->fp);
    d->in_len += got;
    if (got == 0)
        d->in_eof = 1;
    return 0;
}

/* 1 when the file could not be read (card pulled, bad sector): not its end. */
int dec_read_error(const dec_t *d)
{
    return d && d->fp && ferror(d->fp);
}

/* Decodes one MP3 frame into d->pcm. Returns 1 if PCM was produced, 0 at end
 * of stream, -1 on error. */
static int next_mp3_frame(dec_t *d)
{
    for (;;) {
        refill(d);
        if (d->in_len == d->in_pos) {
            return 0;
        }
        mp3dec_frame_info_t info;
        int samples = mp3dec_decode_frame(&d->mp3, d->in + d->in_pos,
                                          (int)(d->in_len - d->in_pos),
                                          d->pcm, &info);
        if (info.frame_bytes > 0)
            d->in_pos += (size_t)info.frame_bytes;
        if (samples > 0) {
            if (d->rate == 0) {
                d->rate = (unsigned)info.hz;
                d->channels = (unsigned)info.channels;
                d->kbps = (unsigned)info.bitrate_kbps;
            }
            d->pcm_len = (size_t)samples * (size_t)info.channels;
            d->pcm_pos = 0;
            return 1;
        }
        if (info.frame_bytes == 0) {
            /* Not enough bytes for a frame: read more, or stop at end of file. */
            if (d->in_eof)
                return ferror(d->fp) ? -1 : 0;
            refill(d);
            if (d->in_len - d->in_pos < IN_KEEP && d->in_eof)
                return ferror(d->fp) ? -1 : 0;
        }
    }
}

static int open_mp3(dec_t *d, const char *path)
{
    d->fp = fopen(path, "rb");
    if (!d->fp)
        return -1;
    d->in = malloc(IN_CHUNK);
    if (!d->in)
        return -1;
    /* Where the audio starts (after an ID3v2 tag) and the file size, for the
     * length and seek estimates. */
    unsigned char h[10];
    if (fread(h, 1, 10, d->fp) == 10 && memcmp(h, "ID3", 3) == 0)
        d->data_start = 10 + ((off_t)(h[6] & 0x7F) << 21 | (off_t)(h[7] & 0x7F) << 14 |
                              (off_t)(h[8] & 0x7F) << 7 | (off_t)(h[9] & 0x7F));
    fseeko(d->fp, 0, SEEK_END);
    d->file_size = ftello(d->fp);
    fseeko(d->fp, 0, SEEK_SET);
    mp3dec_init(&d->mp3);
    /* Read the first frame so the rate and channel count are known up front. */
    if (next_mp3_frame(d) != 1 || d->rate == 0)
        return -1;
    return 0;
}

/* dr_flac's own file callbacks use ftell, which fails past 2 GiB on the
 * 32-bit V1 (a 2.5 GB FLAC would not open). These use 64-bit offsets. */
static size_t flac_read(void *f, void *buf, size_t n)
{
    return fread(buf, 1, n, (FILE *)f);
}

static drflac_bool32 flac_seek(void *f, int off, drflac_seek_origin origin)
{
    int whence = origin == DRFLAC_SEEK_CUR ? SEEK_CUR : origin == DRFLAC_SEEK_END ? SEEK_END : SEEK_SET;
    return fseeko((FILE *)f, (off_t)off, whence) == 0;
}

static drflac_bool32 flac_tell(void *f, drflac_int64 *pos)
{
    off_t p = ftello((FILE *)f);
    if (p < 0)
        return DRFLAC_FALSE;
    *pos = (drflac_int64)p;
    return DRFLAC_TRUE;
}

static int open_flac(dec_t *d, const char *path)
{
    d->fp = fopen(path, "rb");
    if (!d->fp)
        return -1;
    d->flac = drflac_open(flac_read, flac_seek, flac_tell, d->fp, NULL);
    if (!d->flac)
        return -1;
    d->rate = d->flac->sampleRate;
    d->channels = d->flac->channels;
    return 0;
}


/* ---- WAV / AIFF ---- */

static unsigned le16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 |
           (unsigned long)p[3] << 24;
}
static unsigned be16(const unsigned char *p) { return p[0] << 8 | p[1]; }
static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

/* Finishes a raw open: checks the format and clamps the data to the file. */
static int raw_finish(dec_t *d, unsigned long long data_bytes)
{
    if (d->channels < 1 || d->channels > 2 || d->rate == 0 || d->raw_bps < 1 || d->raw_bps > 4)
        return -1;
    if (d->raw_float && d->raw_bps != 4)
        return -1;
    fseeko(d->fp, 0, SEEK_END);
    unsigned long long size = (unsigned long long)ftello(d->fp);
    unsigned long long start = (unsigned long long)d->raw_start;
    if (start > size)
        return -1;
    if (data_bytes > size - start)         /* streamed files carry 0 or 0xFFFFFFFF */
        data_bytes = size - start;
    d->raw_frames = data_bytes / (d->channels * d->raw_bps);
    if (d->raw_frames == 0)
        return -1;
    d->in = malloc(IN_CHUNK);
    if (!d->in)
        return -1;
    d->raw = 1;
    return fseeko(d->fp, d->raw_start, SEEK_SET) == 0 ? 0 : -1;
}

static int open_wav(dec_t *d, const char *path)
{
    d->fp = fopen(path, "rb");
    if (!d->fp)
        return -1;
    unsigned char h[12];
    if (fread(h, 1, 12, d->fp) != 12 || memcmp(h, "RIFF", 4) != 0 || memcmp(h + 8, "WAVE", 4) != 0)
        return -1;
    int have_fmt = 0;
    for (;;) {
        unsigned char c[8];
        if (fread(c, 1, 8, d->fp) != 8)
            return -1;
        unsigned long len = le32(c + 4);
        if (memcmp(c, "fmt ", 4) == 0) {
            unsigned char f[40];
            if (len < 16)
                return -1;
            size_t want = len < sizeof f ? len : sizeof f;
            if (fread(f, 1, want, d->fp) != want)
                return -1;
            unsigned tag = le16(f);
            if (tag == 0xFFFE && want >= 26)
                tag = le16(f + 24);              /* extensible: sub-format GUID starts */
            unsigned bits = le16(f + 14);
            if (tag != 1 && tag != 3)
                return -1;                       /* PCM and float only: no ADPCM, A-law, ... */
            d->channels = le16(f + 2);
            d->rate = (unsigned)le32(f + 4);
            d->raw_bps = bits / 8;
            if (bits % 8 || bits == 0)
                return -1;
            d->raw_float = tag == 3;
            d->raw_u8 = bits == 8;
            have_fmt = 1;
            if (fseeko(d->fp, (off_t)(len - want + (len & 1)), SEEK_CUR) != 0)
                return -1;
        } else if (memcmp(c, "data", 4) == 0) {
            if (!have_fmt)
                return -1;
            d->raw_start = ftello(d->fp);
            return raw_finish(d, len);
        } else if (fseeko(d->fp, (off_t)(len + (len & 1)), SEEK_CUR) != 0) {
            return -1;
        }
    }
}

/* 80-bit IEEE extended, as AIFF stores the sample rate. */
static unsigned long ext80_to_ulong(const unsigned char *p)
{
    int exp = (int)(be16(p) & 0x7FFF) - 16383;
    unsigned long hi = be32(p + 2);              /* mantissa, top 32 bits, explicit leading 1 */
    if (exp < 0 || exp > 31)
        return 0;
    return hi >> (31 - exp);
}

static int open_aiff(dec_t *d, const char *path)
{
    d->fp = fopen(path, "rb");
    if (!d->fp)
        return -1;
    unsigned char h[12];
    if (fread(h, 1, 12, d->fp) != 12 || memcmp(h, "FORM", 4) != 0)
        return -1;
    int aifc = memcmp(h + 8, "AIFC", 4) == 0;
    if (!aifc && memcmp(h + 8, "AIFF", 4) != 0)
        return -1;
    int have_comm = 0;
    for (;;) {
        unsigned char c[8];
        if (fread(c, 1, 8, d->fp) != 8)
            return -1;
        unsigned long len = be32(c + 4);
        if (memcmp(c, "COMM", 4) == 0) {
            unsigned char f[26];
            if (len < 18)
                return -1;
            size_t want = len < sizeof f ? len : sizeof f;
            if (fread(f, 1, want, d->fp) != want)
                return -1;
            d->channels = be16(f);
            unsigned bits = be16(f + 6);
            d->rate = ext80_to_ulong(f + 8);
            d->raw_be = 1;
            if (bits == 0 || bits > 32)
                return -1;
            d->raw_bps = (bits + 7) / 8;
            if (aifc) {
                if (want < 22)
                    return -1;
                if (memcmp(f + 18, "sowt", 4) == 0)
                    d->raw_be = 0;               /* little-endian PCM */
                else if (memcmp(f + 18, "NONE", 4) != 0)
                    return -1;                   /* compressed: ulaw, ima4, ... */
            }
            have_comm = 1;
            if (fseeko(d->fp, (off_t)(len - want + (len & 1)), SEEK_CUR) != 0)
                return -1;
        } else if (memcmp(c, "SSND", 4) == 0) {
            unsigned char o[8];
            if (!have_comm || len < 8 || fread(o, 1, 8, d->fp) != 8)
                return -1;
            d->raw_start = ftello(d->fp) + (off_t)be32(o);   /* offset into the sound data */
            return raw_finish(d, len - 8 > be32(o) ? len - 8 - be32(o) : 0);
        } else if (fseeko(d->fp, (off_t)(len + (len & 1)), SEEK_CUR) != 0) {
            return -1;
        }
    }
}

/* Converts file bytes to 32-bit full scale: 8-bit is unsigned in WAV and
 * signed in AIFF; float is clipped. */
static void raw_convert(const dec_t *d, const unsigned char *src, int32_t *dst, size_t samples)
{
    unsigned bps = d->raw_bps;
    /* Common integer formats: keep format decisions outside the sample loop.
     * Assemble unsigned values before shifting into the signed PCM range. */
    if (!d->raw_float && bps == 2) {
        if (d->raw_be) {
            for (size_t i = 0; i < samples; i++, src += 2)
                dst[i] = (int32_t)((uint32_t)src[0] << 24 | (uint32_t)src[1] << 16);
        } else {
            for (size_t i = 0; i < samples; i++, src += 2)
                dst[i] = (int32_t)((uint32_t)src[1] << 24 | (uint32_t)src[0] << 16);
        }
        return;
    }
    if (!d->raw_float && bps == 3) {
        if (d->raw_be) {
            for (size_t i = 0; i < samples; i++, src += 3)
                dst[i] = (int32_t)((uint32_t)src[0] << 24 | (uint32_t)src[1] << 16 | (uint32_t)src[2] << 8);
        } else {
            for (size_t i = 0; i < samples; i++, src += 3)
                dst[i] = (int32_t)((uint32_t)src[2] << 24 | (uint32_t)src[1] << 16 | (uint32_t)src[0] << 8);
        }
        return;
    }
    for (size_t i = 0; i < samples; i++, src += bps) {
        uint32_t v = 0;
        if (d->raw_float) {
            union { uint32_t u; float f; } x;
            x.u = (uint32_t)(d->raw_be ? be32(src) : le32(src));
            float f = x.f * 2147483648.0f;
            dst[i] = f >= 2147483648.0f ? INT32_MAX : f > -2147483648.0f ? (int32_t)f : INT32_MIN;
            if (x.f != x.f)
                dst[i] = 0;                      /* not a number */
            continue;
        }
        for (unsigned b = 0; b < bps; b++)       /* b 0: the top byte */
            v |= (uint32_t)src[d->raw_be ? b : bps - 1 - b] << (24 - 8 * b);
        if (bps == 1 && d->raw_u8 && !d->raw_be)
            v ^= 0x80000000u;
        dst[i] = (int32_t)v;
    }
}

int dec_open(dec_t **out, const char *path)
{
    *out = NULL;
    /* A FIFO (the player's own /tmp/v1ctl, named by a CUE FILE line) or a
     * device would block the reader or read for ever: music is a regular file. */
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return -1;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned char magic[12] = {0};
    size_t n = fread(magic, 1, sizeof magic, f);
    fclose(f);
    if (n < 2)
        return -1;

    dec_t *d = calloc(1, sizeof *d);
    if (!d)
        return -1;

    int rc;
    if (n >= 4 && memcmp(magic, "fLaC", 4) == 0) {
        d->is_flac = 1;
        rc = open_flac(d, path);
    } else if (n == 12 && memcmp(magic, "RIFF", 4) == 0 && memcmp(magic + 8, "WAVE", 4) == 0) {
        rc = open_wav(d, path);
    } else if (n == 12 && memcmp(magic, "FORM", 4) == 0 &&
               (memcmp(magic + 8, "AIFF", 4) == 0 || memcmp(magic + 8, "AIFC", 4) == 0)) {
        rc = open_aiff(d, path);
    } else if ((n >= 3 && memcmp(magic, "ID3", 3) == 0) ||
               (magic[0] == 0xFF && (magic[1] & 0xE0) == 0xE0)) {
        rc = open_mp3(d, path);
    } else {
        rc = -1;
    }

    if (rc != 0) {
        dec_close(d);
        return -1;
    }
    *out = d;
    return 0;
}

unsigned dec_rate(const dec_t *d) { return d->rate; }
unsigned dec_channels(const dec_t *d) { return d->channels; }

unsigned long long dec_length_frames(const dec_t *d)
{
    if (d->raw)
        return d->raw_frames;
    if (d->flac)
        return (unsigned long long)d->flac->totalPCMFrameCount;
    if (!d->kbps || d->file_size <= d->data_start)
        return 0;
    /* Exact for constant bitrate, an estimate for VBR. */
    return (unsigned long long)(d->file_size - d->data_start) * 8 * d->rate / (d->kbps * 1000ull);
}

unsigned long long dec_seek(dec_t *d, unsigned long long frame)
{
    if (d->raw) {
        if (frame >= d->raw_frames)
            frame = d->raw_frames - 1;
        off_t off = d->raw_start + (off_t)(frame * d->channels * d->raw_bps);
        if (fseeko(d->fp, off, SEEK_SET) != 0)
            return (unsigned long long)-1;
        d->raw_pos = frame;
        return frame;
    }
    if (d->flac) {
        unsigned long long len = d->flac->totalPCMFrameCount;
        if (len && frame >= len)
            frame = len - 1;
        if (!drflac_seek_to_pcm_frame(d->flac, frame))
            return (unsigned long long)-1;
        return frame;
    }
    unsigned long long len = dec_length_frames(d);
    if (!len)
        return (unsigned long long)-1;
    if (frame >= len)
        frame = len - 1;
    off_t off = d->data_start + (off_t)((double)frame / (double)len *
                                        (double)(d->file_size - d->data_start));
    if (fseeko(d->fp, off, SEEK_SET) != 0)
        return (unsigned long long)-1;
    d->in_len = d->in_pos = 0;
    d->in_eof = 0;
    d->pcm_len = d->pcm_pos = 0;
    mp3dec_init(&d->mp3);   /* resyncs on the next frame header */
    return frame;
}

long dec_read(dec_t *d, int32_t *buf, unsigned frames)
{
    if (d->raw) {
        unsigned fb = d->channels * d->raw_bps;
        unsigned long long left = d->raw_frames - d->raw_pos;
        unsigned done = 0;
        while (done < frames && left > 0) {
            unsigned take = (frames - done) < IN_CHUNK / fb ? (frames - done) : IN_CHUNK / fb;
            if (take > left)
                take = (unsigned)left;
            size_t got = fread(d->in, fb, take, d->fp);
            if (got == 0) {
                if (ferror(d->fp) && done == 0)
                    return -1;
                break;
            }
            raw_convert(d, d->in, buf + (size_t)done * d->channels, got * d->channels);
            done += (unsigned)got;
            left -= got;
            d->raw_pos += got;
        }
        return (long)done;
    }
    if (d->is_flac) {
        drflac_uint64 got = drflac_read_pcm_frames_s32(d->flac, frames, buf);
        if (got == 0 && ferror(d->fp))
            return -1;
        return (long)got;
    }

    unsigned ch = d->channels;
    unsigned done = 0;
    while (done < frames) {
        if (d->pcm_pos >= d->pcm_len) {
            int r = next_mp3_frame(d);
            if (r < 0)
                return -1;
            if (r == 0)
                break;
        }
        size_t avail_frames = (d->pcm_len - d->pcm_pos) / ch;
        size_t take = avail_frames < (frames - done) ? avail_frames : (frames - done);
        int32_t *out = buf + (size_t)done * ch;
        for (size_t i = 0; i < take * ch; i++)
            out[i] = (int32_t)d->pcm[d->pcm_pos + i] * 65536;
        d->pcm_pos += take * ch;
        done += (unsigned)take;
    }
    return (long)done;
}

void dec_close(dec_t *d)
{
    if (!d)
        return;
    if (d->flac)
        drflac_close(d->flac);
    if (d->fp)
        fclose(d->fp);
    free(d->in);
    free(d);
}
