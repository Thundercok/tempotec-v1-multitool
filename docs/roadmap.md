# Roadmap

The project is now software-first: make the existing TempoTec V1 a useful
pocket Linux research device, with a music player worth keeping. No ESP32,
radio modules, or other hardware purchases are required for the core project.

The order matters: preserve the device, validate the audio path, finish the
player, then build the research toolbox around the Linux system already on it.

## Current baseline

- [x] Root ADB shell on the modified 1.3 firmware.
- [x] Back up all seven NAND partitions off-device and record hashes.
- [x] Document firmware unpack/repack, recovery, and USB behaviour.
- [x] Build and run the standalone C player from the V1's internal storage.
- [x] Play FLAC and MP3 from the microSD card, including exFAT and files over
  2 GiB.
- [x] Implement library browsing, Artists, Albums, queue, favourites, resume,
  search, History, Most played, shuffle, ReplayGain support, and DAC volume.
- [x] Verify physical keys, USB storage export/eject, and automatic power-off
  on the device.
- [x] Keep the V1-to-coprocessor line protocol and client as an independent
  experiment in `link/`; they are not a dependency of the main project.

See [recovery.md](recovery.md), [hardware.md](hardware.md), and
[the player notes](../player/README.md) for evidence and implementation detail.

## P0 — Protect the device and make work reproducible

- [ ] Keep verified firmware images, partition dumps, and hashes in at least
  two safe locations outside the device.
- [x] Document the known build commands, target ABI, deployment boundary,
  and outstanding reproducibility gaps in [build.md](build.md).
- [x] Record the Mac, Colima VM, cross-compiler target, and sysroot path.
- [x] Find or build a target sysroot compatible with the V1's glibc 2.22
  (`player/tools/toolchain/`, 2026-12-14; the old 2.27 sysroot is not approved
  for deployment).
- [ ] Record ALSA library/header versions and build inputs, plus an ELF
  symbol-version report for a binary built with the compatible toolchain.
  `make -C player elf-report` prints that report (2026-12-13, host-tested
  only).
- [ ] Record the currently flashed firmware and player build identifiers.
- [ ] Keep recovery instructions current whenever the launcher or firmware
  image changes.
- [ ] Avoid experiments that write to the microSD card known to have shown
  corruption. Use a known-good card for further device testing.

**Exit condition:** a reproducible player build and a documented recovery
path that does not depend on guesswork.

## P1 — Make the music player trustworthy

Feature support is not the same as verified audio quality. The goal here is
to understand and validate the complete path from file to headphone output,
not to claim "audiophile" performance or bit-perfect playback without proof.

### Playback reliability

- [ ] Run real FLAC and MP3 albums for extended sessions; check for crashes,
  restarts, dropouts, clicks, and track-transition problems.
- [ ] Test gapless transitions with suitable albums and inspect the playback
  path for unintended pauses or reinitialisation.
- [ ] Test seeking, pause/resume, queue transitions, and repeat/shuffle during
  playback.
- [ ] Confirm Recent and Top plays survive multiple plays and a full reboot.
- [ ] Measure idle and playing CPU use, RSS, and memory pressure; compare with
  HiBy where the comparison is meaningful.
- [ ] Check scrolling and list animations on the physical panel for flicker.

### Audio-path investigation

- [ ] Document the ALSA device, format, channel count, sample rates, and
  buffer/period configuration actually used by the player.
- [ ] Trace whether each source rate reaches the DAC unchanged or is converted
  by ALSA, the kernel driver, or another layer.
- [ ] Check for underruns and log them in a way that can be reproduced.
- [ ] Verify DAC initialisation, output selection, mute state, volume
  attenuation, and behaviour across track changes and reboot.
- [ ] Verify ReplayGain parsing and attenuation with tagged test files,
  including positive gain and clipping protection.
  Host, 2026-12-13: positive and negative gains parse from FLAC and ID3v2.4.
  Still open: attenuation and clipping on the V1.
- [ ] Compare objective checks (format/rate, register state, underruns,
  clipping headroom) separately from listening impressions.

Do not describe playback as bit-perfect until the full route, including
mixing/resampling and hardware configuration, has been demonstrated.

### Player polish

- [ ] Fix missing glyphs with a tested font fallback that fits the device's
  memory and display constraints.
- [ ] Test Top plays persistence and ranking with a larger set of real tracks.
- [ ] Investigate card replacement/remount safely; do not attempt hot swap
  until the mount and card-reset behaviour are understood.
- [ ] Try "Stop if no key" on the V1 (added 2026-12-13, host-tested
  only): warning, cancel, power off on battery, RESUME after the restart.
- [ ] Try on the V1 (added 2026-12-13, host-tested only): sleep timer
  power off, Next folder across real album folders, A-B repeat timing at B,
  Max volume, Playback page scrolling. Then fade (clicks, CPU on MIPS),
  balance on each side of the DAC, Volume at start, Buttons remap.
- [ ] Try on the V1 (added 2026-12-13, host-tested only): lyrics timing,
  real `.m3u` files, Genres, Artists list, the one-time tag reread on the
  256 GB card, and the card rescan after USB storage.
- [ ] Run `fetch/v1fetch.py` on the real card (added 2026-12-13, offline
  tests only): hit rate for lyrics and covers, wrong matches, run time.
- [x] Show covers on Now Playing (2026-12-13, host tests only): own
  baseline JPEG decoder, `cover.jpg` etc. from the album folder.
- [ ] Try covers on the V1: decode time and memory on the X1600, how many
  of the card's covers are progressive or PNG (`fetch/v1fetch.py -v`
  counts progressive ones).
- [x] Embedded FLAC PICTURE / MP3 APIC, PNG, and progressive JPEG cover art
  decoding (`tags.c`, `png.c`, `jpeg.c`, `cover.c`; host-tested). Still open:
  decode time and memory on the physical X1600.
- [x] On-device Device Name & Accent colour switcher in `ui.c` + `ui_theme.h`
  (Ice Blue, Amber Pager, Monochrome persisted via `settings.c`; host-tested).
- [x] CUE sheet parser & gapless album splitter (`player/src/cue.c` + `ui.c`,
  75 fps CD-DA frames, `INDEX 01` ranges, UTF-8 BOM, `engine_play_at()` jump
  on `.cue` files in `MODE_BROWSE`; host-tested). Still open: verify gapless
  chapter transitions on physical V1 hardware.
- [x] Headphone-unplug pause: closed 2026-12-26, the V1 has no jack signal
  (`docs/earphones-plan.md`).
- [x] WAV and AIFF (`decode.c`).
- [ ] Consider AAC/M4A and OGG only after the FLAC/MP3 path is stable and
  measured.
- [x] Bluetooth headphone output through the V1's own BlueALSA (2026-12-25,
  `docs/bt-headphones.md`). Not yet tried with real headphones.

**Exit condition:** long-session playback is stable, the audio path is
documented, and remaining limitations are explicit.

## P2 — Build the pocket Linux research toolbox

Keep tools small, fast, and usable on the V1's constrained Linux 4.4 system
(64 MB configured RAM, old MIPS userspace). Prefer existing system interfaces
and utilities over adding large dependencies.

### System inspector

- [ ] Show kernel and firmware build, uptime, CPU information, memory,
  processes, loaded modules, mounts, and filesystem usage.
- [ ] Display battery and charging state using the interfaces already exposed
  by the PMIC and fuel-gauge drivers.
- [ ] Show process memory and CPU snapshots without leaving large background
  services running.

### Hardware and interface inspector

- [ ] Inventory display, input devices, audio devices, storage, Wi-Fi, and
  Bluetooth from sysfs, procfs, device nodes, and kernel logs.
- [ ] Show which interfaces and drivers are actually present rather than
  assuming a feature exists from a chipset name.
- [ ] Make hardware findings exportable with their source and confidence
  (observed, inferred, or unknown).

### Network and diagnostics

- [ ] Inspect available Wi-Fi interfaces and scan networks using tools and
  driver capabilities confirmed on the device.
- [ ] Add basic network diagnostics: interface state, addresses, routes,
  connectivity checks, and DNS lookup where supported.
- [ ] Provide a readable log viewer for kernel and system logs.
- [ ] Capture a diagnostic snapshot containing system, memory, process,
  mount, interface, and recent-log information.
- [ ] Export snapshots to the microSD card or over the existing ADB workflow.

- [ ] Try on the V1 (added 2026-12-29, host-tested only): USB DAC from the player,
  Throw to TV with a real TV, Wake a PC with a sleeping computer, and how long a
  frame takes while a page slides in.

### Audio & 3.5 mm hardware-lab utilities

- [x] Offline crypto, QR, IR, & signal primitives (`player/src/toolbox.c`, host-tested):
  FIPS 180-4 SHA-256, 8-byte LCD Hex/ASCII formatter, RFC 4648 Base32 +
  RFC 6238 6-digit TOTP generator, ISO/IEC 18004 Version 3-L 29×29 QR encoder,
  Flipper `.ir` parser + TV-B-Gone power sweep, and sine/square/pink/20Hz–20kHz
  log-sweep signal generator with L/R polarity inversion and channel isolation.
- [x] Audio-to-IR Remote Blaster (`Tools > IR Blaster`, `MODE_IR` in `ui.c` +
  `toolbox.c`, host-tested): 24 built-in TV/Projector presets (NEC/NEC16/
  SIRC-12/RC-5), Flipper `/card/ir/*.ir` loader, one-button Power Sweep
  ("TV-B-Gone"), 48/96 kHz inverted-stereo carrier synthesis, and 32-bar LCD
  pulse envelope preview. Still open: physical 3.5 mm dual-IR LED range check.
- [x] Audio FSK Modem (`Tools > Modem`, `MODE_MODEM` in `ui.c` +
  `modem.c`, host-tested): 1200/2200 Hz Hamming-protected acoustic TX over the
  3.5 mm output. Still open: two-way interactive FSK terminal UI.
- [x] Audio Lab Signal & Sweep Generator (`Tools > Signal Gen`, `MODE_SIGGEN` in
  `ui.c` + `toolbox.c`, host-tested): sine, square, pink noise, 20 Hz–20 kHz
  log sweep, `L=-R` phase inversion check, and live oscilloscope preview.
- [x] Offline TOTP 2FA Vault & QR Display (`Tools > 2FA Vault`, `MODE_VAULT`)
  and MicroSD Hex Viewer & SHA-256 Verifier (`Tools > Hex / SHA-256`,
  `MODE_HEX`, host-tested on 240×320 LCD).
- [x] Read-only rescue ISO (Tools > Rescue ISO, `v1-usbdisk on --iso`):
  `.iso` / `.img` files from `<card>/iso` as a read-only ConfigFS USB
  mass-storage image; host-tested.
- [x] Bluetooth Radar: nearby LE devices, and a hot / cold hunt with clicks
  (2026-12-25, `player/README.md`). Installed and tried on the V1.
- [ ] Bluetooth Radar: warn about a tag that travels with you. At home the
  neighbours' tags are always near, so it has to notice a change of place.
- [ ] Passive AP & Channel Radar in `wifi_ui.c`: live RSSI/channel congestion
  graph, Open/WPA2/WPA3 security breakdown, and microSD BSSID logger.
- [ ] Pocket Net Diagnostics: ping, TCP port reachability check, ARP neighbor
  viewer, and `dmesg` / interface snapshot exporter.

### Storage explorer

- [ ] Show mounted filesystems, capacity, free space, and mount options.
- [ ] Browse files and inspect basic metadata without modifying user data.
- [ ] Make destructive actions opt-in and clearly distinguish read-only
  inspection from writes.

**Exit condition:** the V1 can answer useful questions about its own system
and export enough evidence to investigate problems elsewhere.

## P3 — Optional experiments, not core dependencies

- [ ] Continue the existing coprocessor protocol/client experiment in
  `link/` only when it serves a concrete research goal.
- [ ] Revisit an external ESP32 or radio board only if the core device,
  player, and toolbox are already useful and there is a specific capability
  the V1 cannot provide.
- [ ] Keep CC1101, NFC/RFID, IR, and other external-radio work out of the
  default build and main milestone path.

No purchase is needed to complete the core roadmap.

## Backlog (owner, 2026-12-25)

In order. Each is a round of its own.

- [ ] **Music copies itself to the V1.** New albums in a Mac folder go over
  Wi-Fi while the V1 charges. Resumes, only adds, paired devices only. A
  760 MB album arrived in 7 min, started by hand (2026-12-25). Next: start by
  itself, see [music-sync.md](music-sync.md).
- [x] **Our own OS image.** Running on the V1 since 2026-12-25, see
  [own-os.md](own-os.md).
- [ ] **`tool-lm` on the V1.** The C engine matches PyTorch and is measured on
  the V1 (2026-12-25, `lm/README.md`). Still open: a screen in the player.
- [ ] **Deep sleep.** `/sys/power/state` lists `mem`; suspend never tried.

## Constraints and working rules

- Target the V1 as it exists: Ingenic X1600-family platform, MIPS32r2 o32,
  glibc 2.22, Linux 4.4, 240×320 display, and limited RAM.
- Treat hardware details as confirmed only when observed on this unit; label
  third-party claims and deductions as unconfirmed.
- Prefer read-only inspection. Back up before firmware, flash, filesystem,
  or partition changes.
- Keep the music library untouched: no silent transcoding, destructive tag
  edits, or automatic file changes.
- Avoid heavyweight frameworks and persistent background services.
- Every important claim should have a reproducible test, a measurement, or
  an explicit uncertainty label.
