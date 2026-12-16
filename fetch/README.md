# v1fetch: lyrics and covers for the V1 card

Runs on the computer, with the V1's card mounted (Settings > USB storage on
the V1, or a card reader). Python 3.8 or newer, standard library only, so
nothing to install.

```sh
python3 fetch/v1fetch.py /Volumes/V1          # macOS
python3 fetch/v1fetch.py /media/$USER/V1      # Linux
py fetch\v1fetch.py E:\                       # Windows
```

Add `-v` for a line per track and folder, `--dry-run` to look up without
writing.

## What it writes

- **Lyrics:** `Song.lrc` beside `Song.flac` / `Song.mp3`, from
  [LRCLIB](https://lrclib.net). Synced lyrics are taken over plain ones;
  `--synced-only` skips plain ones. The player already reads these
  (Now Playing > Show lyrics, see `player/README.md`).
- **Covers:** `cover.jpg` (or `cover.png` if that is what the archive has)
  in each album folder, from the [Cover Art Archive](https://coverartarchive.org).
  The release comes from the MusicBrainz tags in the files
  (`MUSICBRAINZ_ALBUMID`, `MUSICBRAINZ_RELEASEGROUPID`, or the TXXX frames
  Picard writes); without them, from a MusicBrainz search on album and album
  artist, accepting a score of 90 or more (`--min-score`) and preferring a
  release with the folder's track count. `--size 250|500|1200`, default 500.
- Audio files are never changed. Files are written through a hidden
  temporary name and then renamed.

## What it skips

- A track with `Song.lrc` or `Song.LRC`, or with lyrics in its tags.
- A folder with any of `cover`, `folder`, `front`, `album`, `albumart`,
  `albumartsmall` as `.jpg`, `.jpeg` or `.png` (any case).
- Hidden folders (`.trash` too) and macOS `._` files.
- `--force` fetches again over `.lrc` files and over `cover.jpg` /
  `cover.png`, and for tracks with lyrics in their tags. Other cover files
  (for example `Folder.jpg`) are always kept.

## Network

- LRCLIB: `/api/get` with title, artist, album and length (LRCLIB matches
  within 2 s), then without the album, then `/api/search`, keeping results
  within 2 s of the track's length.
- MusicBrainz: at most one request a second, as its rate limit asks; a
  User-Agent with this repo's address, as it requires.
- 429, 5xx and network errors are retried 3 times with a growing wait; a
  run with no network still finishes and says how many requests failed.
- A file that cannot be written (card read-only or full) is named, the run
  goes on, and v1fetch exits 1. An existing cover is removed only after the
  new one is written.

## Status (2026-12-13)

- **Tested offline only:** 18 tests against a fake LRCLIB, MusicBrainz and
  Cover Art Archive server, and the tag readers against FLAC and MP3 files
  made by ffmpeg (lengths match ffprobe). `make -C fetch test`; CI runs it.
- **Not yet run against the real services:** this repo's build machine
  cannot reach them. The request and answer formats come from their docs,
  read 2026-12-13: LRCLIB's API docs, the MusicBrainz search and rate-limit
  pages, and the Cover Art Archive API page.
- **Covers on the V1 (host tests only):** Now Playing > Show cover reads
  baseline and progressive JPEG and PNG (`player/src/jpeg.c`, `png.c`), so
  nothing needs converting. The summary still counts progressive JPEGs,
  which may take longer to show on the V1 (not measured).
