# Rockbox on the V1, replacing HiBy

Approved by the user on 2026-12-02.

## Why

The HiBy player UI is ugly, cannot be driven with the buttons, and scrolls
menus slowly. The user wants it gone, not hidden. A lighter, faster, button
driven player comes first; our own C + LVGL multitool app (roadmap Phase 4)
comes later.

## Goals

- Rockbox runs as the only player on the V1, driven entirely by the six
  buttons (docs/hardware.md, "Buttons").
- Lighter and faster than HiBy, **measured**: RAM (RSS while playing),
  CPU while scrolling, boot to UI, menu scroll latency.
- The lightest theme: no WPS/SBS theme files, no backdrop, no album art,
  bitmap font, default icons off where possible.
- Wi-Fi, Bluetooth stack, `sys_server`, ADB and the recovery update path
  keep working.

## Non-goals

Bluetooth audio output, our own app, LEDs, USB DAC mode, Flipper plugins,
the native (bare-metal) Rockbox port.

## Anti-goals

- A V1 that reboot-loops with no way in.
- A Rockbox build that is heavier than HiBy. If the measurements say so,
  it is not flashed.

## Constraints

- V1: Ingenic X1600, 64 MB RAM (~27 MB available with HiBy running), no
  swap, glibc 2.22, MIPS32r2 LE o32 hard-float.
- The audio driver needs an 8 MiB contiguous DMA buffer, only available
  near boot (docs/recovery.md). The player must start at boot and keep the
  PCM open.
- Rockbox is GPLv2+. Our changes to it live as patches in `rockbox/` and are
  GPLv2+.
- Downloads need the user's approval each time.

## Approaches considered

1. **Port the hosted `hibyr1` target (picked).** The HiBy R1 has the same
   SoC, RAM, `.upt` layout, keypad (`HIBY_R3PROII_PAD`, the same six keys)
   and ALSA mixer controls (docs/rockbox.md).
2. Dual boot with Rockbox's `hibyos_linux.c` bootloader. Rejected by the
   user: HiBy must be cut.
3. Our own C + LVGL player first. Deferred: months of work before it plays
   music as well.

## Decisions

- **Target** `tempotecv1`, hosted, cloned from `hibyr1`: 240×320 RGB565,
  `HIBY_R3PROII_PAD` keymap unchanged, `HAVE_HIBY_LINUX_CODEC`, `PIVOT_ROOT`
  `/usr/data/mnt/sd_0`, battery from the `axp2101`/`cw2015` sysfs nodes.
- **`memory=6`** in `tools/configure` (5 MiB audio buffer, ~45 s of FLAC).
  Rockbox's hosted `audiobuffer` is `(MEMORYSIZE-1)` MiB of BSS
  (`firmware/core_alloc.c`); R1's `memory=16` would cost ~15 MB once filled.
- **Toolchain**: Rockbox's own `mipsel-rockbox-linux-gnu` (gcc 9.5.0, glibc
  2.27, alsa-lib 1.0.26) built by `tools/rockboxdev.sh` inside the existing
  `colima` Linux VM. After the first build, check that no symbol needs a
  glibc version above 2.22; if one does, switch to `zig cc` targeting
  `mipsel-linux-gnueabihf.2.22`.
- **Source**: Rockbox cloned into `work/rockbox` (gitignored) at a pinned
  commit recorded in `rockbox/README.md`; our changes in `rockbox/patches/`.
- **Lightest theme**: `rockbox/theme/v1-lite.cfg` loaded as the config:
  `wps`, `sbs`, `backdrop`, `iconset`, `viewers iconset` all `-`, album art
  off, a small bitmap font.
- **Launcher** replaces `/usr/bin/hiby_player.sh`: runs Rockbox, and on exit
  reboots, unless it has failed 3 times in a row within a short time
  (counter in `/usr/data`), in which case it stops rebooting and leaves the
  V1 up with ADB.
- **Firmware**: `tools/upt_pack.py` learns to add and remove files (Rockbox
  binary and launcher in, `usr/bin/hiby_player` and `usr/resource` out).
  Rockbox's data (`.rockbox/`) goes on the SD card.
- **Updates without HiBy**: `/usr/bin/bootmode.sh Recovery` over ADB (ADB
  starts at `S90`, before the player at `S92`), documented in recovery.md.

## Gate before flashing

Run Rockbox from the SD card over ADB first (HiBy stopped the
`v1-usbdisk` way; audio may crackle in this test because of the DMA buffer).
Measure against HiBy playing the same FLAC:

| Measure | How |
|---|---|
| RSS while playing | `/proc/<pid>/status` |
| CPU while scrolling a long list | `top -b -d 1` over ADB |
| Boot to UI | stopwatch, then from `dmesg`/log timestamps |
| Buttons | every key in menus and Now Playing |

Flash only if Rockbox is lighter on RSS and CPU and all six keys work.

## Left to the builder

Exact sysfs paths for battery and backlight, the bitmap font choice, the
crash-counter window, and how `upt_pack.py` represents added files in the
pseudo file.
