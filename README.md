# tempotec-v1-multitool

Turning a TempoTec Variations V1 (HiBy OS digital audio player) into a pocket
research tool: the V1 runs the touchscreen UI and stores captures on its
microSD card (and has its own 2.4 GHz Wi-Fi), and an external ESP32-S3 board
does the radio work (Sub-GHz, NFC, 125 kHz RFID, IR).

The layout follows Flipper One (a Linux host plus a microcontroller
coprocessor). The radio features are closer to Flipper Zero.

```
┌──────────── TempoTec V1 ────────────┐   USB OTG or   ┌──── ESP32-S3 board ────┐
│ HiBy OS (Linux 4.4, Ingenic X1600)  │  HID / Wi-Fi / │ CC1101  (Sub-GHz)      │
│ LVGL/SDL app on /dev/fb0            │  internal UART │ PN532   (13.56 MHz)    │
│                                     │ ◄────────────► │                        │
│ captures + logs on microSD          │  line protocol │ RDM6300 (125 kHz)      │
└─────────────────────────────────────┘                │ IR LED / receiver      │
                                                       └────────────────────────┘
```

## Status

Phase 1 reached its exit criterion on 2026-12-01: the V1 runs our
`enable-adb` build of firmware 1.3 and gives a root shell over ADB, and all
seven NAND partitions are backed up off-device with their hashes in
[docs/recovery.md](docs/recovery.md).

Since 2026-12-04 the V1 ran Rockbox in place of HiBy's player, with ADB
kept ([archive/rockbox/README.md](archive/rockbox/README.md), [archive/rockbox/docs/rockbox.md](archive/rockbox/docs/rockbox.md)).
Since 2026-12-09 it runs our own player in C instead (FLAC and MP3, exFAT
card, Artists, Albums, queue, resume; since 2026-12-10 also search, Recent
and Top plays, shuffle, delete to trash): [player/README.md](player/README.md).
Build `v1.3/mod-player-exfat`; the next steps are in
[HANDOFF.md](HANDOFF.md). Firmware updates are now started over ADB, because the HiBy update menu is
gone ([docs/recovery.md](docs/recovery.md), "Updating without the player").

| Phase | Goal | State |
|---|---|---|
| 0 | Identify hardware and firmware format | firmware done, board not opened |
| 1 | Get a shell (UART or modified firmware) | done: root shell over ADB, NAND backed up |
| 2 | Confirm USB host or find an internal UART for the coprocessor | protocol and V1 client drafted; transport not chosen |
| 3 | Build the ESP32-S3 radio board and protocol | parts drafted, board not bought |
| 4 | UI app on the V1 | music player done and flashed; radio UI not started |

Details: [docs/roadmap.md](docs/roadmap.md). Confirmed facts and open
questions: [docs/hardware.md](docs/hardware.md).

## Layout

| Folder | What |
|---|---|
| `player/` | The C music player running on the V1 |
| `link/` | V1 ↔ ESP32-S3 line protocol client and tests |
| `firmware/` | `.upt` pack/unpack, NAND dump, launchers, card tools, their tests |
| `docs/` | Hardware, firmware, recovery, roadmap, protocol, parts |
| `prototype/` | React/Vite theme prototype the player's look comes from |
| `archive/rockbox/` | Superseded Rockbox port (patches, theme, notes) |
| `work/` | Firmware, dumps, sources: gitignored, never committed |

## Tools

```bash
python3 firmware/tools/probe_v1.py          # find the V1 on USB (macOS), print what it exposes
python3 firmware/tools/probe_v1.py --json   # same, as JSON for logging into docs/
python3 -I firmware/tools/upt_unpack.py work/firmware/v1.2/v1.upt work/firmware/v1.2/images
                                   # reassemble kernel + rootfs from a .upt, verifying MD5s
python3 -I firmware/tools/upt_pack.py work/firmware/v1.3/v1.upt work/firmware/v1.3/mod/v1.upt --patch enable-adb
                                   # rebuild a .upt with patches (needs brew squashfs, xorriso)
ANDROID_SERIAL=ingenic_2233 firmware/tools/dump_mtd.sh work/dump/$(date +%Y%m%d)
                                   # back up every NAND partition over ADB (read-only)
firmware/tools/v1_disk.sh on | off | status # the microSD on the Mac over USB, ADB stays up
make -C player test                # player: decoder, UI render and logic checks on the Mac
sh firmware/tests/test_player_launcher.sh   # launcher checks (fake mount)
python3 -m unittest firmware/tests/test_upt_pack.py   # .upt rootfs edits
```

Firmware findings: [docs/firmware.md](docs/firmware.md).

## Rules for this repo

- Back up first. Make a full flash dump and confirm Ingenic USB boot works
  before flashing anything.
- Never commit vendor firmware, flash dumps or keys. `work/` is gitignored for
  them; record their hashes in the docs instead.
- Record each finding in `docs/hardware.md` with its date and how it was
  observed, and keep confirmed facts apart from guesses.
- Only transmit (Sub-GHz, IR) or clone cards on hardware you own or have
  permission to test.
- Always prioritize performance (low RAM, fast boot, minimal UI overhead) over
  visual flair on the 55 MB V1.
