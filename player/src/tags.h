/* Title, artist, album, album artist, genre, track and disc number from the
 * file's own tags: FLAC Vorbis comments, MP3 ID3v2 (TIT2, TPE1, TPE2, TALB,
 * TCON, TRCK, TPOS, TXXX; v2.3 and v2.4) with an ID3v1 fallback. Text is
 * returned as UTF-8; broken bytes become '?'. */
#ifndef PLAYER_TAGS_H
#define PLAYER_TAGS_H

#define TAG_MAX 256

typedef struct {
    char title[TAG_MAX];
    char artist[TAG_MAX];
    char album[TAG_MAX];
    char albumartist[TAG_MAX];   /* ALBUMARTIST / "ALBUM ARTIST" / TPE2 */
    char genre[TAG_MAX];         /* GENRE / TCON; ID3v1 numbers become names */
    int track, disc;   /* 0 when not tagged */
    /* ReplayGain (REPLAYGAIN_TRACK_GAIN / _ALBUM_GAIN, Vorbis comment or ID3v2
     * TXXX), in hundredths of a dB; has_* is 0 when the tag is missing. */
    int rg_track, rg_album;
    int has_rg_track, has_rg_album;
} tags_t;

/* Fills `t` (empty strings when a tag is missing). Returns 1 if any tag was
 * found, 0 if none, -1 if the file cannot be read. Reads only the header and
 * tag blocks, never the audio. */
int tags_read(const char *path, tags_t *t);

/* Lyrics kept in the file: FLAC LYRICS or UNSYNCEDLYRICS, MP3 ID3v2 USLT
 * (first frame). Lines stay apart ('\n'). Returns the length, 0 if none,
 * -1 if the file cannot be read. */
int tags_lyrics(const char *path, char *out, unsigned size);

/* Embedded cover picture (FLAC PICTURE block or MP3 ID3v2 APIC frame; prefers
 * front cover type 3). Allocates *out_data (caller frees). Returns 1 if found,
 * 0 if none, -1 if the file cannot be read. */
int tags_cover(const char *path, unsigned char **out_data, unsigned *out_size);

/* ID3v1 genre number 0..79 to its name, NULL outside. */
const char *id3_genre_name(int n);

#endif
