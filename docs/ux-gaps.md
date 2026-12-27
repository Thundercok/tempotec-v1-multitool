# UX gaps against HiBy and Sonix

Drafted 2026-12-13; rows 8, 12 and 13 brought up to date 2026-12-16 from `player/src`. Rows marked "Done on host" were built on host only. HiBy features are taken from
HiBy's own R1 guide (https://guide.hiby.com/en/docs/products/audio_player/hiby_r1/guide,
read 2026-12-13); the R1 runs HiBy OS on an X1600-family chip like the V1.
Our side is read from `player/src` at commit `967523d` plus the 2026-12-13
"Stop if no key" change.

Sonix is the open-source replacement player (GPL-3.0, C, LVGL 9) from
`Jepl4r/sonix-player`, written for the HiBy R3 Pro II; the V1 port is the fork
`mr-f0xx/sonix-player-tempotec-v1` (others copy it). It installs as a full
`.upt` firmware update, like our modded image. Sonix features below come
from that fork's README and FEATURES.md (GitHub copies stored 2026-10-09 and
2026-10-16, read 2026-12-13). Neither page says which features were tried on
a V1, so every Sonix entry is "claimed", not confirmed. The owner treats Sonix
as the direct rival: full-featured, but not the look and feel they want.

## Already on par (code; most tried on the V1, see `player/README.md`)

Folders, Artists, Albums, search, favourites, queue, History, Most played,
shuffle, repeat, gapless, resume after power off, ReplayGain (off, track,
album), screen timeout, brightness, key lock with the screen off, battery
level, auto power off when idle, USB storage. A simulated USB DAC screen is
still in the code (`v1_dac.c`, `ui_dac_open`) but in no menu since 2026-12-26:
nothing reads `/dev/uac_sa` yet.

## Gaps, in the suggested order

Effort is a guess from the code, not measured. V1 limits that drive it:
240x320, 5 keys, 64 MB RAM, MIPS32r2 with an FPU (hard-float).

| # | HiBy has | Sonix claims | We have | Effort | Note |
|---|---|---|---|---|---|
| 1 | Sleep shutdown: powers off at the set time | Sleep timer pauses (audiobooks); auto power off 30 s to 6 h | Done on host 2026-12-13: At sleep end, Power off (default) or Pause | small | Same battery problem as "Stop if no key"; reuse `poweroff_now()`. Sonix does not say whether its auto power off fires while music plays |
| 2 | Fade in and out | Fade 1 to 12 s at track changes | Done on host 2026-12-13: Fade Off/0.3 to 2 s (play, pause, resume, skip) | small | Ramp the samples or the DAC attenuation on play, pause and skip |
| 3 | Play through folders / albums | Album and folder chaining | Done on host 2026-12-13: Next folder (Files lists only; album lists not yet) | small | Next folder in library order when the list ends |
| 4 | Maximum volume limit, default volume at power on, balance | Balance ±20 dB in 0.5 dB steps; volume kept per output; line out | Done on host 2026-12-13: Max volume, Volume at start, Balance ±10 dB | small | Balance through the separate Left/Right DAC volume controls (from `audio.c`; not tried) |
| 5 | A-B repeat | Not listed | Done on host 2026-12-13 (Now Playing menu) | small | Seek back to A at B; Now Playing menu. A lead over Sonix |
| 6 | Cover art, embedded or external, on Now Playing | Cover art, Cover Flow, four Now Playing layouts, art screensaver | Done on host: Now Playing > Show cover, `cover.jpg`/`cover.png` from the album folder or embedded FLAC/MP3 pictures, own integer baseline/progressive JPEG and PNG decoders; `fetch/v1fetch.py` saves `cover.jpg` | medium | Left: time on the V1 not measured |
| 7 | Playlists | Make, rename, reorder; save and load extended `.m3u` on the card | Done on host 2026-12-13: Lists > Playlists reads `.m3u`/`.m3u8` (no editing) | medium | Read `.m3u` from the card; the card stays read-only |
| 8 | Browse by genre and album artist | Album artist; A to Z strip; sort ignores case, accents, "The"; CUE sheets | Done on host 2026-12-13: Library > Genres; albums by album artist; Settings > Artists list; CUE sheets (`cue.c`) | medium | `tags.c` reads GENRE and ALBUMARTIST; index cache version 4 |
| 9 | Lyrics (.lrc, embedded or beside the file) | Not listed | Done on host 2026-12-13: `.lrc` beside the file or embedded, synced or plain | medium | Already in the owner's backlog (2026-12-11). A lead over Sonix |
| 10 | EQ, MSEB | 10-band EQ, 10-band PEQ (loads Equalizer APO files), MSEB, crossfeed, width | PEQ done on host 2026-12-13: 5 bands (low/high shelf, peak), preamp, presets, Playback > Equalizer; AutoEQ/APO ParametricEQ.txt import (fitted onto 5 bands) and crossfeed done on host the same day. Left: more bands, MSEB, width | large | Owner's backlog; the filters are fixed point (`eq.h`), which the FPU does not require: measure float against fixed point before changing; measure CPU |
| 11 | Theme colour, UI themes, font size | Dark, light and three palettes; six fonts plus your own; boot screens | One look | large | Theme engine idea in `docs/overhaul-plan.md`, not approved. Look is where the owner wants to differ from Sonix |
| 12 | Bluetooth output (LDAC, aptX, AAC, SBC) | Bluetooth out and in (code; README says not confirmed on the V1) | Out: BT Headphones screen, 2026-12-25 (`docs/bt-headphones.md`; no real headphones tried yet). In: Bluetooth DAC mode (A2DP sink: phone plays through the V1), `tools/bt-dac.sh` + Tools screen, host-tested only (see `docs/bt-dac.md`) | unknown | The stock firmware already runs `bluealsa -p a2dp-source` (docs/bt-dac.md); our player does not use it yet |
| 13 | Gain setting, DSD, more formats | High gain, DAC filters, DSD (DoP or PCM), Opus, AAC/ALAC, APE, WavPack, AIFF | FLAC, MP3, WAV, AIFF; CUE sheets for single-file FLAC/WAV albums | unknown | No DSD, Opus, AAC/ALAC, APE, WavPack yet |
| 14 | Button settings | Remap the three media keys and two volume keys | Done on host 2026-12-13: Settings > Buttons (Now Playing only) | small | Fits the 5-key V1 well |
| 15 | Battery care | Charge limit 80 to 100 %; show or hide percent | Percent shown | unknown | Needs a charger register or sysfs knob on the V1; not found yet |

## Sonix only, not planned here

Suggested, for the owner to confirm: streaming (Tidal, Qobuz, Subsonic,
podcasts, radio), AirPlay, DLNA, Wi-Fi transfer, phone remote (SonixLink),
EPUB reader, Game Boy emulator and other games. Each costs RAM and battery on
a 64 MB, 5-key device, and none fixes a daily playback problem.

## Where we lead Sonix (from its pages, 2026-12-13)

- Stop if no key: powers off after 1 to 4 h of playing with no key press.
  Sonix lists no such guard.
- New player builds go to `/usr/data/player/bin` over ADB, with no reflash;
  Sonix ships each change as a new `.upt`.

Each item needs a host test and a try on the V1 before it is called done.
"Done on host" means coded and host-tested only.

## 2026-12-26: looked at again (Sonix 1.8.0 for the V1, read, not tried)

`Jepl4r/sonix-player` answers 404 now; the V1 fork is alive (106 stars, commits
the same day). Taken from its FEATURES.md, release notes and issues.

- **Closed today:** the list and its shuffled order survive a power off (Sonix
  keeps its queue; we kept only the song), and search finds artists and albums.
- **Not a gap for this owner:** Ogg, Opus, AAC, APE and DSD. All 2,563 music files
  on the card are FLAC.
- **Still theirs:** making and changing playlists on the V1, choosing several
  songs at once, moving a row of the queue. Parked by the owner.
- **Ours by design:** everything works with five keys. Sonix leans on touch; its
  users still ask for a key that goes back or home (issue 600) and got a lock for
  Prev / Next with the screen off only on 2026-12-25.
