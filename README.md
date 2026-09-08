# TempoTec V1 Pocket Linux Lab

Turn the TempoTec Variations V1 into a pocket Linux research device that also happens to be a **serious music player**.

The V1 is a small Linux computer with a touchscreen, physical controls, microSD storage, Wi-Fi, Bluetooth hardware and a dual-CS43131 DAC design. This project explores what can be done with the device we already own: understand its firmware, build useful system tools, and make the music experience genuinely worth keeping.

The project is software-first. It does not depend on buying an ESP32, radio modules or other expansion hardware.

## The idea

This is not a Flipper Zero clone, and it is not just a replacement music player. It is a small, inspectable Linux system built around three things:

1. **Understand the machine.** Inspect the firmware, kernel, drivers, storage, peripherals and runtime behaviour. Keep findings reproducible and distinguish measurements from assumptions.
2. **Make the machine useful.** Build practical on-device tools for system inspection, network diagnostics, logs, files and research workflows.
3. **Keep the audio excellent.** The player is a first-class part of the project, not a demo or an afterthought. Preserve the source audio path, make playback reliable, and validate sound on the actual hardware.

## What runs on the V1

| Area | Purpose | Current state |
|---|---|---|
| Linux / firmware | Root access, firmware inspection, safe deployment and recovery | Root ADB access; all seven NAND partitions backed up off-device with hashes |
| Music player | A native C player for local FLAC, MP3, WAV and AIFF libraries | Runs on the V1; see player/README.md |
| System research | Hardware inventory, process/resource inspection, logs and diagnostics | Research notes and device probes exist; on-device toolbox is the next focus |
| Network tools | Wi-Fi discovery and network diagnostics using the V1's own radio | In the player code, host-tested only: Wi-Fi list, join and saved passwords (Settings > Wi-Fi, `wifi_ui.c`), interface, route and ARP readout (`netdiag.c`); no V1 run recorded yet |
| Storage tools | Inspect cards, filesystems, capacity and device mounts | Firmware and USB-storage utilities exist |
| External radio experiments | Optional future experiments with a separate coprocessor | Deferred; not part of the core project |

## The music player

The V1 runs our own music player written in C. It replaced the stock HiBy player and the earlier Rockbox experiment.

Current implementation includes:

- FLAC, MP3, WAV and AIFF playback through ALSA; CUE sheets for single-file albums.
- Gapless playback and support for files larger than 2 GiB.
- exFAT and FAT microSD cards.
- Artist, album, album-artist and genre libraries built from tags, with a cached index; `.m3u`/`.m3u8` playlists.
- Queue, favourites, resume, Recent, Top plays, folder bookmarks and smart lists.
- Search, shuffle, scrolling titles and delete-to-trash.
- Lyrics (`.lrc` or embedded) and cover art on Now Playing.
- ReplayGain Track / Album / Off; 5-band parametric EQ with AutoEQ import; crossfeed; fade; balance; A-B repeat; sleep timer.
- DAC volume control and device-specific CS43131 setup; USB DAC and Bluetooth DAC modes.
- Control from a Mac over ADB (`player --ctl`, host/quickpick).
- A custom Reload interface designed for the V1's 240×320 display.

Everything added after 2026-12-10 is host-tested only until a dated V1 run is recorded in player/README.md.

The player is already running on the device, but **feature presence is not the same as proven audio quality**. The remaining work includes long-session listening, playback across representative sample rates and formats, checking for glitches or unintended resampling, verifying gain behaviour, and documenting what has actually been heard and measured.

### Audio principles

- Local files should remain the source of truth; the player should not silently transcode or alter a library.
- Keep the default playback path simple and avoid unnecessary DSP.
- ReplayGain is optional and must not cause clipping when applying gain.
- Treat DAC configuration, sample-rate handling, volume and mute behaviour as hardware-specific engineering, not assumptions based on a library API.
- Separate objective checks (format, sample rate, underruns, CPU use) from subjective listening notes.
- Do not call playback bit-perfect or audibly superior until it has been tested and the claim is supported.

See player/README.md for implementation notes and the dated device-test record.

## Pocket Linux research toolbox

Small tools that run on the V1 itself and expose the system rather than hide it behind a generic dashboard.

In the player now (Home > Tools; host-tested, no V1 run recorded unless player/README.md says so):

- **Wi-Fi:** scan, join and saved passwords (Tools > Wi-Fi or Settings > Wi-Fi); Wi-Fi Radar lists SSID, BSSID, channel and signal, with CSV export to the card.
- **Net Diag:** interface, route and ARP readout, saved to `netdiag.txt` on the card.
- **Hex / SHA-256:** file hex view and hash check.
- **2FA Vault:** offline TOTP codes.
- **Signal Gen** and **IR Blaster:** test tones and IR codes through the headphone output.
- **USB storage**, **Rescue ISO**, **USB Serial** and **Modem** (short text between two devices over audio).

Still planned:

- **System inspector:** kernel and build details, CPU, memory, uptime, processes, loaded modules and mounted filesystems.
- **Log viewer:** browse and filter kernel and system logs, with safe export to microSD.
- **Storage explorer:** card usage, mounts, filesystem information and large files, without destructive changes by default.
- **Research utilities:** diagnostic snapshots, run comparisons and timestamped reports.

Each tool should have a clear purpose, a low resource cost and a way to verify its output against the underlying Linux system.

## Reverse-engineering work already completed

- Modified firmware 1.3 to enable root access over ADB.
- Backed up all seven NAND partitions off-device and recorded their hashes.
- Implemented firmware unpacking and repacking tools, including integrity checks and firmware patching.
- Documented recovery paths, USB behaviour, device hardware and known limitations.
- Built deployment and microSD USB-storage helpers.
- Replaced the stock player with our own C implementation.

The V1 has a Linux 4.4-based HiBy OS, an Ingenic X1600-family platform, 64 MB physical RAM as reported by the device, a 240×320 display and two CS43131 DACs. See docs/hardware.md for observations, sources and confidence levels. Do not treat unconfirmed chip markings or inferences as established facts.

## Project direction

The project is intentionally software-first and constrained to the hardware already available.

**In scope now**
- The V1 itself, its existing Wi-Fi and Bluetooth hardware, microSD, ADB and documented firmware interfaces.
- A reliable, high-quality local music player.
- Linux inspection, network diagnostics, storage tools and research utilities.
- Reproducible firmware analysis, deployment and recovery.

**Deferred**
- ESP32-S3 or other external coprocessors.
- CC1101 Sub-GHz, PN532 NFC, 125 kHz RFID and IR modules.
- Any feature that requires buying hardware before the core device is useful.

The earlier V1-to-ESP32 line protocol and client are retained as an independent experiment in link/. They are not a dependency of the current roadmap.

## Repository layout

| Path | Contents |
|---|---|
| player/ | Native C music player, tests and implementation notes |
| fetch/ | Computer-side tool: lyrics (.lrc) and covers for the card; see fetch/README.md |
| host/quickpick/ | Mac app: control the player over ADB (hotkey ⌃⌥⌘V); see host/quickpick/README.md |
| src/, server.ts, tools/ | Web toolkit: player simulator, C99 compile check and reference pages (`bun install && bun run dev`, then http://localhost:3000) |
| firmware/ | Firmware tools, NAND backup, launchers, card utilities and tests |
| docs/ | Hardware, firmware, recovery, roadmap and protocol notes |
| link/ | Deferred V1-to-coprocessor protocol experiment |
| prototype/ | React/Vite theme prototype used as a visual reference |
| archive/rockbox/ | Superseded Rockbox port and research notes |
| work/ | Local firmware, dumps, sources and logs; gitignored and never committed |

## Development and verification

Run the host-side checks from the repository root (the same steps as CI,
`.github/workflows/ci.yml`; `make -C player test` needs ffmpeg, lame and
python3, the firmware tests need squashfs-tools):

- bun install && bun run lint && bun run build && bun run test
- make -C player test
- make -C player check-san (ASan and UBSan)
- make -C player check-bt-dac
- make -C link test
- make -C fetch test
- sh firmware/tests/test_launcher.sh
- sh firmware/tests/test_player_launcher.sh
- sh firmware/tests/test_wifi_scripts.sh
- python3 -m unittest firmware/tests/test_upt_pack.py

Useful device and firmware tools:

- python3 firmware/tools/probe_v1.py
- python3 firmware/tools/probe_v1.py --json
- python3 -I firmware/tools/upt_unpack.py work/firmware/v1.2/v1.upt work/firmware/v1.2/images
- python3 -I firmware/tools/upt_pack.py work/firmware/v1.3/v1.upt work/firmware/v1.3/mod/v1.upt --patch enable-adb
- ANDROID_SERIAL=ingenic_2233 firmware/tools/dump_mtd.sh work/dump/DATE
- firmware/tools/v1_disk.sh status

Device builds and tests must account for the V1's old MIPS userspace and limited memory. Host tests are useful, but they do not replace testing on the actual player.

## Safety and evidence rules

- Back up before any firmware or storage operation. Verify backup hashes.
- Never commit vendor firmware, NAND dumps, private keys or personal data. Keep local material under the gitignored work/ directory.
- Record device findings with a date and the method used to observe them.
- Label claims as confirmed, inferred or untested. A successful build is not proof that a feature works on the V1.
- Prefer read-only inspection. Make destructive actions explicit and require confirmation.
- Keep recovery instructions current before changing boot or launcher behaviour.
- Do not transmit, clone or modify signals or credentials belonging to devices or systems without authorization.

## Current references

- Player implementation and device test log: player/README.md
- Hardware notes: docs/hardware.md
- Firmware analysis: docs/firmware.md
- Recovery and flashing: docs/recovery.md
- Roadmap: docs/roadmap.md
- Deferred coprocessor protocol: docs/protocol.md
