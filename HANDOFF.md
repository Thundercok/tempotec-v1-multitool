# Handoff: standalone C player on the TempoTec V1

Rewritten 2026-12-10. Read this first, then `player/README.md` (full log of
what was seen on the V1) and `docs/recovery.md` (flashing, md5s).

## Where things stand

- **Goal:** a light, easy player on the V1. Wi-Fi, Bluetooth, ADB and
  recovery must keep working.
- **Direction changed on 2026-12-09.** Rockbox (flashed 2026-12-04, last
  build `mod-rockbox-blankfix`) was replaced by our own player in C, with no
  Rockbox code. Rockbox work is kept in `archive/rockbox/`.
- **Flashed now:** `v1.3/own-os-2/v1.upt`, md5 `723eaa4a…`, running since
  2026-12-25 04:18: our own start-up, see `docs/own-os.md`. The previous image
  is `mod-player-exfat` (`656524e9…`); a copy is on the card as
  `mod-player-exfat-v1.upt.bak`.
- **The player binary is not in the image.** The launcher runs
  `/usr/data/player/bin/player` (internal flash). New player builds are
  pushed there over ADB; no reflash is needed. The 2026-12-10 features run
  this way.
- **On GitHub** as `Thundercok/tempotec-v1-multitool` (pushed 2026-12-09).
  Push only when the owner asks. Their email is in every commit.
- **Commits are backdated** by the owner. Ask for the date; commit only when
  asked. No AI names in commits or PRs.

## What the player does

C; FLAC, MP3, WAV and AIFF (CUE sheets for single-file albums). Reads the card; it writes there only when asked: Delete
(moves to `<card>/.trash/`) and the Net Diag and Profiler > Wi-Fi channels exports (`netdiag.txt`, `wifi_bssids.csv`). State goes to
`/usr/data/player`.

| Area | State |
|---|---|
| Decode and playback | FLAC, MP3, WAV, AIFF through ALSA; gapless; files over 2 GiB |
| DAC | `Output Port Switch`=2 at start and before each PCM open; volume is the DAC's |
| Look | Reload theme: cobalt/sky, ribbons, Galmuri pixel font, UTF-8 and CJK; long titles scroll |
| Home | Now Playing card and five cards: Music, Sound, Connect, Settings, Tools; each opens one column, its screens and settings (`hgroups[]` in `ui.c`, pictures in `icons.c`); hold Power goes Home from anywhere |
| Queue | Controls > Queue shows all that plays next: added songs first (max 512, saved across restarts), then the rest of the list. Hold Play (0.7 s) on any song adds it |
| Tags | Background index cached in `/usr/data/player/index`; artists split on "&", "feat." etc.; albums sorted by disc and track |
| Search | Letter strip, live results over title, artist, album, file name |
| Lists | Held Next/Prev jumps a letter at a time (Library, Artists, Albums) |
| Plays | Recent (100) and Top plays (100); a track counts after 30 s or half |
| Shuffle | Shuffle all songs (hold Play on Home) and in every list menu |
| Delete | Hold Play on a track; confirm starts on Cancel; file goes to `.trash` |
| Card | exFAT or FAT; the player mounts it itself if nothing is mounted |
| Resume | Position saved every 30 s, on pause and on exit; Home shows RESUME |
| USB storage | Settings: card to the computer; back by itself on eject (not tried on the V1) |
| Auto power off | Settings > If paused: Stay on/10-60 min idle, not while charging (tried on the V1 2026-12-10) |
| If playing | Settings: Stay on/1-4 h (default 2 h) of playing with no key, then power off; not while charging (2026-12-13, not tried on the V1) |
| Sleep timer end | Settings > After sleep: Power off (default) or Pause; 30 s warning, any key cancels (2026-12-13, not tried on the V1) |
| Next folder | Playback: Off/On; at a folder's end (repeat off) the next folder with music, gapless (2026-12-13, not tried on the V1) |
| A-B repeat | Controls (hold Play in Now Playing); cleared on a new track (2026-12-13, not tried on the V1) |
| Max volume | Playback: Off/-6 to -24 dB (2026-12-13, not tried on the V1) |
| Fade | Playback: Off/0.3 to 2 s on play, pause, resume, skip (2026-12-13, not tried on the V1) |
| Balance | Playback: ±10 dB in 0.5 dB steps via DAC Left/Right volume (2026-12-13, not tried on the V1) |
| Start volume | Settings: Last used or a fixed -12 to -36 dB (2026-12-13, not tried on the V1) |
| Buttons | Settings: remap the 5 keys in Now Playing (2026-12-13, not tried on the V1) |
| Lyrics | Controls > View > Lyrics: `.lrc` beside the file or embedded, synced (2026-12-13, not tried on the V1) |
| Playlists | Music > Playlists: `.m3u`/`.m3u8` from the card, read-only (2026-12-13, not tried on the V1) |
| Genres, album artist | Music > Genres; albums by album artist; Settings > Artists list (2026-12-13, not tried on the V1) |
| Equalizer | Playback > Equalizer: 5-band PEQ (shelves, peaks), preamp, 6 presets + Custom; integer biquads, bit-exact when off (2026-12-13, not tried on the V1) |
| AutoEQ import | Equalizer > AutoEQ: `ParametricEQ.txt` from `EQ/` on the card, fitted onto the 5 bands with a safe preamp (2026-12-13, host tests only, not tried on the V1) |
| Crossfeed | Playback > Crossfeed: Off/Low/Medium/High, integer, bit-exact when off or mono (2026-12-13, host tests only, not tried on the V1) |
| Spectrum, meters | Now Playing: real 20-band spectrum (integer FFT of what is played) and an L/R peak/RMS meters view (2026-12-13, host tests only, not tried on the V1) |
| Card rescan fix | A rescan after USB storage now runs; before, only the first scan ran (2026-12-13, host test only) |
| Album covers | Controls > View > Cover: `cover.jpg`/`cover.png` from the album folder or embedded FLAC PICTURE / MP3 ID3v2 APIC, own baseline/progressive JPEG and PNG decoders (host tests only, not tried on the V1) |
| Lyrics and covers fetcher | `fetch/v1fetch.py` on the computer: `.lrc` from LRCLIB, `cover.jpg` from the Cover Art Archive (2026-12-13, offline tests only, not run against the real services) |

Seen on the V1 with the owner's 256 GB exFAT card (2026-12-09): 2810 tracks,
card read 25 ms, Home 251 ms after start, RSS about 2.4 MB. On 2026-12-10:
`top` showed the player at 17% CPU while scrolling.

## Confirmed

- 2026-12-10: the owner says the physical keys work ("thử phím is fine").
- 2026-12-10 (keys injected over ADB): search, Recent, jump by letter,
  shuffle all, delete to trash (`player/README.md`).

## Not confirmed yet

1. **Sound heard by the owner** after the DAC fix; a long listening session.
2. **Top plays** after several plays; Recent and plays after a restart.
3. **Hot swap of the card.** The old mount goes stale; reboot after changing
   cards.
4. **Idle CPU and RAM against HiBy** (the Rockbox numbers are in
   `work/logs/20261202_rockbox_vs_hiby.txt`). Put off by the owner on
   2026-12-10.
5. **Flicker** while scrolling or sliding, not checked by eye.
6. Some artist names show "?" for glyphs the fonts lack.
7. Cause of the old track restarts is "likely" the DAC port, not proven.

## Not in the player

Headphone-unplug pause is not done (`docs/hardware.md`: no signal found; the
test was incomplete, so do not call it impossible). No filters.

## Commands

```sh
cd player
make test                              # host: decoder, UI render, 100+ checks
make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1   # glibc 2.22 toolchain, docs/build.md
make elf-report OUT=build/player.v1    # must say "ok: nothing newer than GLIBC_2.22"
firmware/tests/test_player_launcher.sh          # launcher checks (from repo root)
```

Restart on the V1 after pushing a new player: `adb reboot`.
Do not run `start-stop-daemon -S -b -x /usr/data/player/start.sh` while a
player is running: on 2026-12-14 that started a second player beside the
old one; `adb reboot` left one (`adb shell pidof player`).
(`nohup ... &` dies when the shell closes.) A new player build goes to
`/usr/data/player/bin/player`; restart as above. Only launcher or system
changes need a new image: build and flash it as in `docs/recovery.md`,
"Updating without the player". Device build needs glibc
2.22 at most.

## Dangers

- **Never restart `hiby_player` or the launcher without care:** audio can
  break; reboot if it does.
- **Do not write to the DAC chips with `csreg ... w`.** Reads are fine.
  Writes were done once without asking.
- **Never run `fsck -y` on a mounted volume.**
- **The old 2 GB SD card was failing.** The 256 GB exFAT card is the
  current one. Back up before any write to a card.
- Do not use USB mass storage mode (Mac and V1 would both write).
- Test tones and `/usr/data/player/volume` from 2026-12-08 may still be on
  the V1. Delete when done.

## Rules from the owner

- Write all the code. No `TODO(human)`.
- Reply in Vietnamese in the project; short replies.
- Commit or push only when asked.
- Ask before each download: file, source and size.
- Never commit vendor firmware, dumps or keys. `work/` stays out of git.
- The owner types their own `sudo` password.
- In docs, keep confirmed and unconfirmed facts apart, with dates.
- Never offer a rollback to HiBy or stock; give forward options only.

## Only on this Mac, not in git

| Path | What |
|---|---|
| `work/dump`, `work/firmware` | flash backup, vendor firmware, built `.upt` images |
| `work/rockbox` | Rockbox source (old path), rebuild with `archive/rockbox/apply.sh` |
| `work/themes`, `work/theme-test` | theme sources and tests |
| `work/tools` | small test programs (key presses, DAC registers) |
| `work/logs` | build logs and measurements |

Open question: three files (glib, libffi, zlib) were downloaded into the
colima VM at `~/rbdev/dl` without approval. The owner has not said to delete
them.

## Next steps

1. Done 2026-12-10: USB storage and auto power off both work on the V1
   (`player/README.md`). The Library now keeps its folder after USB storage
   (tried on the V1 2026-12-10).
2. Done 2026-12-10: Home has four cards with groups, Shuffle all card,
   key lock, ReplayGain (`player/README.md`). Still to do: ReplayGain on tagged files.
3. Owner listens for a long session; log what breaks.
4. Measure CPU and RAM while idle, playing and scrolling (later).
5. Pick the next feature (see the roadmap).
