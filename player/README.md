# V1 standalone player

Written in C for the V1, no Rockbox code. Plays FLAC and MP3 from the card,
read-only. Settings go to internal flash (`/usr/data/player`), never the card.

## Status (2026-12-08)

- **Confirmed on the V1** (screen capture, log, and playback by ADB):
  browser and Now Playing draw; FLAC and MP3 decode and play through ALSA;
  track 1 advances to track 2 and stops at the end of the folder.
- **Not yet confirmed:** the physical buttons (key injection is not possible
  over ADB here; the owner must press them), audible sound level, behaviour
  on the real card, and the screen-off power key (untested on the V1: the
  backlight is set through `/sys/class/backlight/backlight_pwm0/brightness`).
- **Not in this version:** flashing (not agreed with the owner), backlight
  timeout (screen off is manual only), gapless
  MP3 (about 0.05 s of padding), headphone-unplug pause (see `docs/hardware.md`).

## Buttons

| Key | Browser | Now Playing |
|---|---|---|
| Play/Pause | open folder or play file | pause or resume |
| Next | cursor down | next track |
| Prev | cursor up | previous track (restarts after 3 s) |
| Vol+ / Vol- | volume 0-20 | volume 0-20 |
| Power | parent folder | short press: screen off (keeps playing), any key wakes it; hold 1 s: back to browser |

## Layout

- `src/decode.c`, `src/vendor_impl.c`: FLAC and MP3 (`third_party/`, see its README)
- `src/engine.c`: playback thread; `src/audio.c`: ALSA (device) or paced stub (host)
- `src/gfx.c`, `src/font5x7.c`: framebuffer (`/dev/fb0`, RGB565) and a 5x7 font
- `src/input.c`: evdev keys on `event0`, `event2`, `event3` (`docs/hardware.md`)
- `src/ui.c`: browser and Now Playing; `src/library.c`: folder listing

## Build and test

```sh
make test                    # host: decoder test, UI render check, PNG screens
KEEP=1 sh tests/run_ui.sh    # keep the screens and print their folder
make device CC=mipsel-rockbox-linux-gnu-gcc OUT=build/player.v1   # in colima
```

Device build needs glibc 2.7 at most (the V1 has 2.22). Checked 2026-12-08.

## Run on the V1 (manual, not flashed)

Stops Rockbox, so the player owns the screen and audio. Reboot to return to
the flashed Rockbox.

```sh
adb push build/player.v1 /usr/data/player/bin/player
adb shell 'chmod 755 /usr/data/player/bin/player; kill <rockbox pid>; cd /usr/data/player; \
  PLAYER_STATE_DIR=/usr/data/player nohup ./bin/player /usr/data/player/music </dev/null >/tmp/player.log 2>&1 &'
```

`PLAYER_AUTOPLAY=1` starts playback on the first entry (test hook).

## Test music on the V1 (2026-12-08)

`/usr/data/player/music/` holds two generated test tones (FLAC and MP3), and
`/usr/data/player/volume` is set to 4. Delete them when done. Nothing was
written to the SD card.
