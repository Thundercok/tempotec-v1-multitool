<p align="center">
  <img src="docs/images/hero.png" alt="V1 Multitool: a music player and pocket toolkit in C for the TempoTec Variations V1. Two screens: Home and Now Playing.">
</p>

<p align="center">
  <a href="https://github.com/Thundercok/tempotec-v1-multitool/actions/workflows/ci.yml"><img src="https://github.com/Thundercok/tempotec-v1-multitool/actions/workflows/ci.yml/badge.svg" alt="CI status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-black" alt="MIT licence"></a>
</p>

# V1 Multitool

**A small, quiet music player that replaces the stock system on the TempoTec Variations V1. Written in C, driven by five keys.**

> [!WARNING]
> **This is an alpha.** It has run on one V1, the author's. It replaces the system of
> your player, and it may go wrong. The older TempoTec V1 and V1-A are other machines:
> do not use it there. Read [INSTALL.md](INSTALL.md) before you flash anything.

[Install](INSTALL.md) · [What it does](#what-it-does) · [What it does not do](#what-it-does-not-do) · [Numbers](#numbers) · [Inside the V1](#inside-the-v1) · [Contribute](CONTRIBUTING.md)

## Screens

| Now Playing | Lists | Search |
|:---:|:---:|:---:|
| <img src="docs/images/screen-now.png" width="240" alt="Now Playing: bars over the title Harbour Lights, the progress and the next song"> | <img src="docs/images/screen-albums.png" width="240" alt="Albums, five to a page, with the song that plays at the bottom"> | <img src="docs/images/screen-search.png" width="240" alt="Search for DEN finds the artist Đèn Dầu, then songs"> |
| **Lyrics** | **Controls** | **Tools** |
| <img src="docs/images/screen-lyrics.png" width="240" alt="Now Playing with lyrics, the line now sung in white"> | <img src="docs/images/screen-controls.png" width="240" alt="Controls over the song: shuffle, repeat, queue, favourite, equalizer"> | <img src="docs/images/screen-tools.png" width="240" alt="Tools: Profiler, Tag Watch, Net Diag, IR Blaster and more"> |

<sub>Drawn by the player's own code on a computer, with an invented library. Not photos of the device.</sub>

## What it does

**Music**

- FLAC, MP3, WAV and AIFF, gapless; CUE sheets and `.m3u` playlists from the card.
- Folders, artists, albums, genres, New songs, Unplayed, History, Most played, Rated songs, favourites.
- Search that needs no accents: `NGOT` finds "Ngọt". Only letters that still lead
  somewhere stay on the strip, so a song is about 24 key presses away in a library of 2,500.
- Switch it off in the middle of a shuffle of everything, and it goes on there, in the
  same order.
- A queue you can see and change, sleep timer, A-B repeat, speed, lyrics (`.lrc` or
  embedded), ReplayGain.
- Five-band equalizer, AutoEQ / Equalizer APO files from the card, crossfeed, balance, fades,
  Dynamic EQ, Adaptive Loudness, and optional crossfade between folders.
- The sound card of a computer: it plays, the V1 sounds, with the V1's own volume keys. One
  press saves the last two minutes of it to the card.
- Send the music to a TV or speaker on the Wi-Fi (DLNA).
- Hand the card to a computer over USB and get it back when you eject it. Delete moves a
  song to `.trash` on the card; nothing is erased. Card Actions can copy, move and rename.
- Letters for Vietnamese, Japanese, Korean and Chinese titles, in one pixel font.

**Deck**, because it is a small Linux computer after all

- A map of the Bluetooth and Wi-Fi devices around you, and a watch for trackers that
  travel with you.
- Logs you in to a computer over the cable: user, password and 2FA code, kept on the V1.
- Your own shell scripts, one press each; deleted files back from a USB stick.
- Net diagnostics, wake a sleeping computer, signal generator, IR blaster over the headphone jack, text modem,
  USB serial console, read-only rescue ISO for a computer, 2FA codes, hex viewer.

Each feature's state is in the [player log](player/README.md): seen on the V1, or tested
on a computer only. USB DAC was started, played to and stopped on the V1
(2026-12-30). **Still computer-only, so far:** CUE sheets, AIFF, playlists,
ReplayGain by ear, Bluetooth headphones with real headphones, sending music to a
TV, waking a computer, ratings and the other 2027-01-02 listening screens, most
of the tools. The checklist for the next device pass is
[docs/device-proof.md](docs/device-proof.md).

## What it does not do

- No streaming services, AirPlay or podcasts; it sends to a DLNA TV but plays from none. No DSD, AAC, Ogg, Opus, APE or WavPack.
- No touch: everything is on the keys.
- It cannot pause when you pull the headphones out; we measured, and the jack does not tell.
- It does not claim to sound better. The path to the DAC has not been measured.

Want those things? [Sonix for the V1](https://github.com/mr-f0xx/sonix-player-tempotec-v1)
does far more. This project goes the other way: few things, light, and quick on five keys.

## Numbers

Measured on the author's V1 in December 2026.

| | |
|---|---|
| Player starts, after the kernel | 2.6 s (4.4 s with the stock start-up scripts) |
| Processor while a FLAC plays, screen off | about 4 % ¹ |
| Memory of the player | about 6 MB of 64 |
| Battery | 460 s for each percent, nearly all of it playing: about 13 hours ² |
| Firmware package | 23 MB (stock 1.3: 40 MB) |

<sub>¹ Without the sound driver and the copy to the screen. ² Worked out from one run from 100 % to 62 %, not a full discharge.</sub>

## Install

[INSTALL.md](INSTALL.md) has the steps, the risks and the way back. In short: download the
[release](https://github.com/Thundercok/tempotec-v1-multitool/releases), get a copy of
TempoTec's own 1.3 firmware, run one script that checks it and puts the two together, and
update the V1 from the card.

This project **does not distribute vendor firmware**, and will not.

### Try it without a V1

You need a C compiler, `make`, `ffmpeg`, `lame` and Python 3 with Pillow.

```sh
git clone https://github.com/Thundercok/tempotec-v1-multitool.git
cd tempotec-v1-multitool/player
KEEP=1 sh tests/run_ui.sh
```

This runs the real interface on a generated card and prints the folder with every screen
as a PNG.

## Inside the V1

What we found on our own unit. The docs mark each finding as confirmed or not.

| Part | Finding |
|---|---|
| **System** | Linux 4.4.94 on an Ingenic X1600-family chip, 64 MB of RAM, glibc 2.22 |
| **Sound** | Two Cirrus CS43131 DACs, identified by their ID registers. The driver is named after a different chip |
| **Updates** | `.upt` files carry MD5 checksums and no signature, so a rebuilt image is accepted |
| **Recovery** | A separate recovery system sits in its own flash partition and applies the updates |

More in [hardware.md](docs/hardware.md), [firmware.md](docs/firmware.md),
[own-os.md](docs/own-os.md), [recovery.md](docs/recovery.md) and [security.md](docs/security.md).

## What is where

| Path | Contents |
|---|---|
| [`player/`](player/README.md) | The player, its tests and the dated log |
| [`firmware/`](firmware) | The start-up system, the image maker, flashing and backup |
| [`host/`](host) | For the Mac: [QuickPick](host/quickpick/README.md) controls the player over USB, [v1drop](host/v1drop/README.md) copies new music, [v1breach](host/v1breach/README.md) is a game between the V1 and your Mac |
| [`fetch/`](fetch/README.md) | Adds lyrics and covers to the card |
| [`lm/`](lm/README.md) | An experiment: a tiny language model on the V1 |
| [`docs/`](docs) | Hardware, firmware, build and recovery notes |
| [`archive/`](archive/rockbox/README.md), [`prototype/`](prototype), [`link/`](link), [`reports/`](reports) | Earlier steps, kept for the record |

## Tests

`make test` runs all of them; none touches a V1. [CI](.github/workflows/ci.yml) does the same
on every push.

## Your own gear only

The network, IR, keyboard and 2FA tools are for devices and accounts that are yours, or that
you may use. [`hidserver`](player/src/hidserver.c), which types into a computer over Wi-Fi, is
not part of the player or the release: its token crosses the network unencrypted.

## Licence and credits

[MIT](LICENSE), but for the parts of others ([third_party](player/third_party/README.md)):

- Decoders: [dr_flac](https://github.com/mackron/dr_libs) and [minimp3](https://github.com/lieff/minimp3).
- Pixel fonts: [Galmuri](https://github.com/quiple/galmuri) by Lee Minseo (SIL OFL 1.1) and 18-Fixed.
- `archive/rockbox/` holds patches to [Rockbox](https://www.rockbox.org), which is under the GPL.

An independent project, not affiliated with TempoTec or HiBy. Trade marks belong to their owners.
