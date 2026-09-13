<p align="center">
  <img src="docs/images/hero.png" alt="V1 Multitool: our own music player and pocket toolkit, in C, for the TempoTec Variations V1. Two player screens: Home, and Now Playing with a spectrum.">
</p>

<p align="center">
  <a href="https://github.com/Thundercok/tempotec-v1-multitool/actions/workflows/ci.yml"><img src="https://github.com/Thundercok/tempotec-v1-multitool/actions/workflows/ci.yml/badge.svg" alt="CI status"></a>
</p>

# V1 Multitool

**A music player and pocket toolkit, written in C, that replaces the stock player on the TempoTec Variations V1.**

The V1 is a small Linux computer: 64 MB of RAM, a 240×320 screen, five keys plus Power, and two CS43131 DACs.
This repo has the player, the tools to put it there, and notes on how the device works.

[Screens](#screens) · [Features](#features) · [Build and install](#build-and-install) · [Inside the V1](#inside-the-v1) · [Docs](#docs)

## Screens

| Waves | Lyrics | Albums |
|:---:|:---:|:---:|
| <img src="docs/images/screen-waves.png" width="240" alt="Now Playing with left and right waveforms"> | <img src="docs/images/screen-lyrics.png" width="240" alt="Now Playing with synced lyrics, the current line in white"> | <img src="docs/images/screen-albums.png" width="240" alt="Album list with artist and track count"> |
| **Search** | **Tools** | **Signal generator** |
| <img src="docs/images/screen-search.png" width="240" alt="Search with a letter strip and live results"> | <img src="docs/images/screen-tools.png" width="240" alt="Tools list: USB storage, Wi-Fi, Wi-Fi Radar, Modem and more"> | <img src="docs/images/screen-signal-gen.png" width="240" alt="Signal generator showing a sine wave"> |

<sub>Drawn by the player's own code, run on a computer with generated audio and an invented music library. Not photos of the device.</sub>

## Features

### Ran on the V1

Each of these has a dated entry in the [player log](player/README.md).

- **Playback:** FLAC and MP3 from the microSD card, with volume set in the DAC.
- **Big cards:** exFAT and FAT. A 256 GB card with 2,810 tracks, and a 2.48 GB FLAC that opens and seeks.
- **Library:** folders, artists and albums, built from tags. Search shows results as you type.
- **Finding music:** hold a key to jump letter by letter, shuffle every song, or reopen a recent track.
- **Titles in many scripts:** Vietnamese and Japanese titles from the owner's card. Some rare characters still show as "?".
- **Delete to trash:** the file moves to `.trash` on the card. Nothing is erased.
- **USB storage:** hand the card to a computer. It comes back when you eject it.
- **Power:** key lock while the screen is off, and auto power off when idle.

Measured on 2026-12-09 builds: Home appeared about 250 ms after the player started, and the player used about 2.4 MB of RAM.

### Tested on the computer only

These are in the code and pass tests on a computer. No run on the V1 is recorded yet.

| Area | What is there |
|---|---|
| **Listening** | Gapless playback, WAV and AIFF, CUE sheets, `.m3u` playlists, genres, synced lyrics |
| **Sound** | 5-band parametric EQ, AutoEQ import, crossfeed, balance, fades, volume limit |
| **Now Playing** | Live spectrum, left and right waves, A-B repeat |
| **Timers** | Sleep timer that powers off, and a stop when no key is pressed for hours |
| **Network** | Wi-Fi join, Profiler (Bluetooth and Wi-Fi map, channels, CSV export), Net Diag |
| **Lab tools** | Signal generator, IR blaster and text modem over the headphone jack |
| **Files and codes** | Hex viewer, SHA-256, offline 2FA codes, read-only Rescue ISO |
| **Mac app** | [QuickPick](host/quickpick/README.md): control the player over a USB cable |

### Partly working

- **ReplayGain:** the setting is in the player, but it has not been tried on the V1 with tagged files.
- **Bluetooth DAC** (a phone plays through the V1): the script connected a phone and ran on the V1. Nobody has confirmed the sound by ear, and the player's screen for it has not run there. See [bt-dac.md](docs/bt-dac.md).
- **USB DAC:** a simulation, so it is not in the menus. The V1 does not act as a USB sound card yet.

## Build and install

### Try it on a computer

You need a C compiler, `make`, `ffmpeg`, `lame` and Python 3 with Pillow.

```sh
git clone https://github.com/Thundercok/tempotec-v1-multitool.git
cd tempotec-v1-multitool/player
KEEP=1 sh tests/run_ui.sh
```

This runs the real interface against a generated music card and prints the folder with every screen as a PNG.

### Put it on a V1

> [!WARNING]
> This replaces the V1's firmware. A bad image can leave the device unable to start, and no automatic fallback is known.
> It has been done on one V1, running firmware 1.3. Read [recovery.md](docs/recovery.md) first.

You need your own copy of the stock 1.3 `v1.upt`. This repo does not include vendor firmware.

**1. Build the player** on Ubuntu 24.04. The toolchain matches the V1's glibc 2.22; [build.md](docs/build.md) lists the packages.

```sh
cd player
sh tools/toolchain/fetch_sources.sh ~/v1-src
sh tools/toolchain/build_v1_toolchain.sh ~/v1-src ~/x-tools/v1
make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1
make elf-report OUT=build/player.v1
```

The last line must end with `ok: nothing newer than GLIBC_2.22`.

**2. Turn on ADB and back up.** From the repo root, make an image that only adds a root shell. It needs `squashfs-tools`, `xorriso` and `bsdtar`.

```sh
mkdir -p work/adb work/player
python3 -I firmware/tools/upt_pack.py stock/v1.upt work/adb/v1.upt --patch enable-adb
```

Copy `v1.upt` and `v1_md5.txt` from `work/adb` to the card with a card reader, then run the V1's own firmware update.
Once `adb devices` lists the V1, save all seven flash partitions:

```sh
ANDROID_SERIAL=ingenic_2233 firmware/tools/dump_mtd.sh work/dump/first
```

**3. Copy the player over.** It lives in internal flash, outside the firmware image.

```sh
adb shell 'mkdir -p /usr/data/player/bin'
adb push player/build/player.v1 /usr/data/player/bin/player
adb shell 'chmod 755 /usr/data/player/bin/player'
```

**4. Flash the image that starts it**, the same way as in step 2.

```sh
python3 -I firmware/tools/upt_pack.py stock/v1.upt work/player/v1.upt \
  --patch enable-adb --patch fast-boot \
  --add firmware/tools/device/v1-player-launcher:/usr/bin/hiby_player.sh:755
```

**5. Add the USB storage helper**, once the V1 is back on ADB. This installs it and prints its status.

```sh
firmware/tools/v1_disk.sh status
```

**Later updates need no flashing.** Push a new build and run `adb reboot`. [player/README.md](player/README.md#run-on-the-v1) shows how to keep the old build and put it back.

## Inside the V1

What we found on our own unit. The docs mark each finding as confirmed or not.

| Part | Finding |
|---|---|
| **System** | Linux 4.4.94 on an Ingenic X1600-family chip, 64 MB of RAM, glibc 2.22 |
| **Sound** | Two Cirrus CS43131 DACs, identified by their ID registers. The driver is named after a different chip |
| **Updates** | `.upt` files carry MD5 checksums and no signature, so a rebuilt image is accepted |
| **Recovery** | A separate recovery system sits in its own flash partition and applies the updates |
| **Backup** | All seven flash partitions were read out and hashed |

More in [hardware.md](docs/hardware.md), [firmware.md](docs/firmware.md) and [security.md](docs/security.md).

## What is next

- Long listening sessions on the V1, checking for dropouts and clicks.
- Running the computer-tested features on the device.
- Tracing the path from file to DAC. Until that is done, we make no claim that playback is bit-perfect or sounds better.

The full list is in [roadmap.md](docs/roadmap.md).

## Repo map

| Path | Contents |
|---|---|
| [`player/`](player/README.md) | The music player, its tests and the dated device log |
| [`firmware/`](firmware) | Unpack, repack and back up firmware; launchers; card and Wi-Fi helpers |
| [`host/quickpick/`](host/quickpick/README.md) | Mac app that controls the player over ADB |
| [`fetch/`](fetch/README.md) | Computer tool that adds lyrics and covers to the card |
| [`docs/`](docs) | Hardware, firmware, build, recovery and roadmap notes |
| [`src/`](src), [`server.ts`](server.ts), [`tools/`](tools) | Web toolkit: player simulator and reference pages |
| [`prototype/`](prototype) | The theme prototype the player's look came from |
| [`link/`](link) | Paused experiment: a protocol for an external radio board |
| [`archive/rockbox/`](archive/rockbox/README.md) | Our earlier Rockbox port, replaced by this player |

## Tests

Run these from the repo root. None of them touches a V1.

```sh
make test                  # player, link, fetch and firmware tools
make -C player check-san   # player tests under ASan and UBSan
bun install && bun run lint && bun run build && bun run test   # web toolkit
```

[CI](.github/workflows/ci.yml) runs the same checks on every push to `main`.

## Ground rules

- **Back up first**, and check the hashes, before any firmware or card operation.
- **Never commit** vendor firmware, flash dumps, keys or personal data. They belong in `work/`, which git ignores.
- **Say what was seen.** Device findings carry a date and a method. A passing test is not proof that a feature works on the V1.
- **Your own gear only.** Use the network, IR and 2FA tools on devices and accounts you are allowed to use.

## Docs

| To do this | Read |
|---|---|
| See what ran on the V1, and when | [player/README.md](player/README.md) |
| Build for the V1 | [build.md](docs/build.md) |
| Flash, back up or recover | [recovery.md](docs/recovery.md) |
| Learn the hardware | [hardware.md](docs/hardware.md) |
| Continue the work | [HANDOFF.md](HANDOFF.md) |

## Credits

- Decoders: [dr_flac](https://github.com/mackron/dr_libs) and [minimp3](https://github.com/lieff/minimp3).
- Pixel fonts: Galmuri by Lee Minseo (SIL OFL 1.1) and 18-Fixed. Versions and licences are in [third_party](player/third_party/README.md).

This is an independent project, not affiliated with TempoTec or HiBy.
