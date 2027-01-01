# Overhaul plan v2: "Trust first"

Status (2027-01-01): **steps 0 and 2 are committed** and run on the V1.
USB DAC (step 4.3) is on `main` and was started, played to and stopped on
the V1 on 2026-12-30 (`player/README.md`). Step 3 (the `ui.c` split) is
still open. The owner does not run tests: they report from daily use, and the
player keeps its own fault log (`/usr/data/player/faults.log`). Device proof
for this cut is [device-proof.md](device-proof.md).

## Goal in one line

The V1 player you never have to think about: full-quality sound, no dropouts,
Bluetooth headphones, long battery, five keys, and proof for each claim.

## Why this direction

| Way | Gives | Costs | Verdict |
|---|---|---|---|
| **A. Trust first** | Better sound path, real Bluetooth and USB audio, proof on the device | Few new screens to show off | **Pick** |
| B. Feature race with Sonix | Streaming, games, themes | Sonix already ships these and updates often; more RAM, battery and bugs | No |
| C. Fork Sonix | All its features at once | GPL-3.0, LVGL, its look; throws away our player | No |

Sonix (`mr-f0xx/sonix-player-tempotec-v1`, v1.8.0, 2026-12-16) has streaming,
DLNA, video, games, podcasts and themes. Its open issues include Bluetooth
routing faults with unexpected reboots (265) and "battery draining too fast"
(613). We cannot out-feature it. We can be smaller, steadier and measured.

## What the research found

| # | Finding | Source | Effect |
|---|---|---|---|
| 1 | **24-bit files are cut to 16-bit**, without dither. Every stage takes `int16_t` and ALSA opens `S16_LE` | `decode.h`, `audio.c`, `engine.c` | Biggest sound gap. Step 2 |
| 2 | **One thread reads the card, decodes and writes the DAC**, with 0.1 s of buffer and normal priority | `engine.c`, `audio.c` | A slow card read over 0.1 s is a dropout. Step 2 |
| 3 | ALSA may **resample silently** (`soft_resample` = 1, `default` device first). Underruns are recovered but never counted | `audio.c` | Cannot prove the path today. Step 2 |
| 4 | **The V1 has an FPU** (`/proc/cpuinfo`, X1600E datasheet) and our binary is already hard-float | `reports/evidence/cpuinfo.txt` | "No FPU" in our docs is wrong. Float is allowed where it measures faster |
| 5 | **18 features were never tried on the V1** | `player/README.md` (Status; `HANDOFF.md` is gone) | Step 1 and step 5 |
| 6 | `ui.c` is **14,414 lines** (`cf0c51f`), 30+ modes in one file | `player/src/ui.c` | Two people editing it will collide. Step 3 |
| 7 | **Bluetooth headphones look feasible**: the firmware ships `bluealsa` 4.1.1 in source mode, its ALSA plugin, LDAC, aptX and AAC libraries | `work/firmware/v1.3`, `docs/bt-dac.md` | Roadmap said "unknown". Step 4 |
| 8 | **Our USB DAC screen is simulated.** Sonix gets real audio by reading `/dev/uac_sa`, 32 to 384 kHz; the old plan looked for an ALSA capture card | `ui.c`, Sonix `PATCHES.md` | Step 4 uses `/dev/uac_sa` |
| 9 | **No headphone-unplug signal exists**: the switch reads 1 plugged or not | Sonix `PATCHES.md`, matches `docs/hardware.md` | Drop that roadmap item |
| 10 | Very short ALSA periods (about 5 ms) froze a real V1; 20 ms periods work | Sonix issue 545 | Never go under 11 ms periods |
| 11 | Fonts are 3.3 MB of the 4.1 MB binary | `font_data.c` | Fine: read-only pages load on demand. Leave it |

Sonix facts are its authors' reports, not our measurements. Take facts from it,
never code: it is GPL-3.0.

## The work, in order

### Step 0. One clean base

Done 2026-12-25: `main` is level with `origin/main`, the USB Inspector work is
kept, and the "no FPU" lines are corrected. Still to do: commit.

### Step 1. Test bench on the V1

- Planned, not built: `make test-hardware`: push the build over ADB, drive it with `--ctl`, and
  save CPU, RSS, underruns and battery to `reports/`.
- Probes, read-only on the DAC registers:
  - Done: `hw:0,0` takes 24-bit, not 32-bit (`docs/hardware.md`).
  - Integer against float speed for the EQ loop.
  - Does `/dev/uac_sa` appear when the gadget is bound, and can ADB stay up?
  - Does `bluealsa` in source mode play a tone to real headphones?
- Try the 18 untried features over ADB. Each gets pass, fix or remove.

**Done when:** every probe has a dated yes or no in `docs/hardware.md`.

### Step 2. Audio engine 2

```
card -> [reader thread] -> buffer (1.5 MB) -> [output thread] -> DAC, 24-bit
         decodes           4.4 s at 44.1 kHz   volume, speed, EQ,
                           1 s at 192 kHz      crossfeed, fade, meters
```

Built 2026-12-25:

- Samples are 32-bit inside and leave as 24-bit. If 24-bit is refused: 16-bit
  with dither.
- The hardware is opened at the file's own rate; no hidden resampling.
- The effects sit after the buffer, so volume, EQ and pause act at once.
- The 75% and 125% speeds still work in 16 bits inside.
- On the V1, volume at 0: card and CPU kept busy for 36 s, 14 fast skips,
  rate changes from 44.1 to 192 kHz: 0 breaks. A forced 2 s stall was logged
  as 1 break, so the counter works.

**Open:** a night-long run, battery use, and how it sounds.

### Step 3. Split `ui.c`

- Every screen becomes its own file with the same five functions: open,
  action, tick, wait, draw. `wifi_ui.c` already works this way.
- One table maps a mode to its screen and replaces the scattered mode checks.
- Order: tools first, then lists, then Settings, then Home and Now Playing.
- Pure moves. No look or key changes. The rendered test screens must match
  before and after, pixel for pixel.
- One screen group per commit, agreed with whoever is editing the UI.

**Done when:** `ui.c` is under 2,000 lines, no screen file is over 1,000, and
all render tests match.

### Step 4. Real wireless and USB audio

1. **Bluetooth headphones.** Scan, pair, reconnect to the last one, show the
   codec. Link lost means pause, never a jump to the headphone jack. Volume
   keys drive the headphones. **Built and installed 2026-12-25**; real
   headphones not tried yet (`docs/bt-headphones.md`).
2. **Bluetooth DAC.** The screen exists and is host-tested; get it working on
   the V1.
3. **USB DAC.** Built 2026-12-29 and run on the V1 from its page on
   2026-12-30: 30 minutes with nothing missing. ADB and USB DAC share one
   controller, so leaving the screen must always bring ADB back. The
   computer-visible name **TempoTec V1** needs the new `v1-usbdac` script
   on the device, not only the player.

**Done when:** each one plays for 2 h with nothing in the fault log, and
ADB is back after leaving USB DAC.

### Step 5. Battery, soak, release 2.0

- Baseline first: one review measured 12.5 h on the stock player (3.5 mm, low
  gain, volume 25). Measure ours the same way.
- Then cut waste: Wi-Fi and Bluetooth off when unused, no redraws with the
  screen off, longer sleeps while the ring buffer is full.
- Full run on the release build: music overnight, card pulled, cable in and
  out, power off while playing.

**Done when:** battery is at least 12.5 h in that test, the 18-feature list has
no "not tried" left, and `player/README.md`'s Status describes 2.0.

## Limits

| Limit | Value |
|---|---|
| Memory (RSS) while playing | 12 MB or less (6.3 MB measured on 2026-12-18; stock player 12 MB) |
| CPU, 44.1 kHz FLAC, screen off | Set from the step 1 baseline; must not rise in 2.0 |
| CPU while scrolling | 17% or less (measured 2026-12-10) |
| Newest glibc symbol | 2.22 |
| ALSA period | 11 ms or longer |

## Not in 2.0

- Streaming, podcasts, video, games, themes.
- New tools. The existing ones stay and get fixes only.
- Touch input: the hardware is there, but this is a five-key player.
- New cover art or EQ features, and the big-card Home.
- Pause on headphone unplug: no signal to read.
- DSD, AAC, Opus: look again after 2.0, on top of the 32-bit path.

## Risks

| Risk | Answer |
|---|---|
| 24-bit sounds wrong on the V1 | `PLAYER_16BIT=1` forces dithered 16-bit |
| LDAC encoding is too heavy for one core | Fall back to AAC or SBC; measure in step 1 |
| Wi-Fi and Bluetooth share one radio chip | Turn Wi-Fi off during Bluetooth playback if it stutters |
| The UI split collides with other UI edits | Small commits, one screen group at a time |
| Bad build on the V1 | Keep `player.bak`, as the deploy steps already say |

## Sources

- Sonix for the V1: <https://github.com/mr-f0xx/sonix-player-tempotec-v1> (README, FEATURES.md, PATCHES.md, read 2026-12-24)
- Bluetooth output through BlueALSA on the related HiBy R1: <https://github.com/bidhata/hiby-r1-rockbox-bt>
- X1600E datasheet: <https://www.mouser.lt/datasheet/2/198/X1600_X1600E_DS-3196268.pdf> (search summary only)
- Battery figure: <https://www.hifioasis.com/reviews/tempotec-variations-v1-review/> (search summary only)
