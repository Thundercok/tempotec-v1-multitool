#include "decode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "dr_flac.h"
#include "minimp3.h"

#define IN_CHUNK (16 * 1024)   /* MP3 bytes read from the file at a time */
#define IN_KEEP  (4 * 1024)    /* refill when fewer bytes than this remain */

struct dec {
    int is_flac;
    unsigned rate, channels;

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
                return 0;
            refill(d);
            if (d->in_len - d->in_pos < IN_KEEP && d->in_eof)
                return 0;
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

int dec_open(dec_t **out, const char *path)
{
    *out = NULL;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned char magic[4] = {0, 0, 0, 0};
    size_t n = fread(magic, 1, sizeof magic, f);
    fclose(f);
    if (n < 2)
        return -1;

    dec_t *d = calloc(1, sizeof *d);
    if (!d)
        return -1;

    int rc;
    if (n == 4 && memcmp(magic, "fLaC", 4) == 0) {
        d->is_flac = 1;
        rc = open_flac(d, path);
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
    if (d->flac)
        return (unsigned long long)d->flac->totalPCMFrameCount;
    if (!d->kbps || d->file_size <= d->data_start)
        return 0;
    /* Exact for constant bitrate, an estimate for VBR. */
    return (unsigned long long)(d->file_size - d->data_start) * 8 * d->rate / (d->kbps * 1000ull);
}

unsigned long long dec_seek(dec_t *d, unsigned long long frame)
{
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

long dec_read(dec_t *d, int16_t *buf, unsigned frames)
{
    if (d->is_flac) {
        drflac_uint64 got = drflac_read_pcm_frames_s16(d->flac, frames, buf);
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
        memcpy(buf + (size_t)done * ch, d->pcm + d->pcm_pos, take * ch * sizeof(int16_t));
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
