# Our own OS image for the V1

Written 2026-12-25. **Status: running on the V1 since 2026-12-25
04:18 (`own-os-2`), as 0.1.0-alpha.1 since 2026-12-26 19:31.** Each section says what was measured on the V1, what was read
from code, and what is only calculated.

Goal: switch on and go straight to our player, with the vendor's userland
start-up gone. The vendor's kernel, u-boot and recovery slot stay.

| Part | Flash | In this image |
|---|---|---|
| u-boot | mtd0 | not in the package |
| kernel | mtd1 | the vendor's, byte-identical, but **written again** (see "The kernel is rewritten") |
| root file system | mtd2 | ours: vendor libraries and drivers, our start-up and player |
| recovery kernel and system | mtd3, mtd4 | not in the package |
| boot selector `ota` | mtd5 | set by the recovery system, as in every update |
| `/usr/data` | mtd6 | not in the package; settings stay |

## What `sys_server` does

Read from the 1.3 binary and seen running on the V1, 2026-12-25.

- It is a socket server (`/var/run/sys_server`) for Wi-Fi, WPA, Bluetooth,
  mounts, USB, Find my device, DLNA, AirPlay and Samba. It acts when a client
  asks. The client was `hiby_player`, which our builds do not run.
- With no client it does two things: it removes leftover `/data/mnt/*` folders
  once, and it listens to BlueZ, where it registers a media player object
  (`/org/bluez/hiby/player`).
- It has **no** part in the power key, charging, backlight, screen, battery or
  power-off. The player and the kernel do those.
- Cost: 3.3 MB RSS, 14 threads.

**Decision: remove it, and put no daemon in its place.** Possible loss: song
titles on Bluetooth headsets that ask for them, since the player does not
register a media player object itself. Not checked with a headset.

## The vendor's start-up, script by script

Times are seconds since the kernel started, measured on the V1.

| Script | Does | Needed by | Time | Now |
|---|---|---|---|---|
| `S10mdev` | device nodes | everything | 0.87 | in `rcS` |
| `S11module_driver_default` | 30 drivers, one after another | screen, keys, sound, card | 0.95–3.15 | in `rcS`, same order, 29 of them |
| (`cywdhd` among them) | Wi-Fi driver, about 0.57 s | Wi-Fi, Bluetooth power | | after the player |
| `S11jpeg_display_shell` | vendor logo | nobody | background | no logo: Home as it was, `v1-boot` |
| `S20urandom` | saves a seed on a read-only root | nobody, it cannot work | short | removed |
| `S21mount_ubifs` | mounts `/usr/data` | player, settings | 3.20–3.42 | `v1-data` |
| `S30dbus` | message bus | Bluetooth only | 3.50 | when Bluetooth is first used |
| `S39_recovery.recovery` | wipes `/data` if a flag file exists | HiBy's factory reset | short | removed |
| `S40network` | `lo` only | local sockets | short | one line in `rcS` |
| `S43wifi_bcm_init_config` | MAC address, Wi-Fi config | Wi-Fi | 3.57 | with the Wi-Fi driver |
| `S50sys_server` | see above | `hiby_player` | 3.60 | removed |
| `S90adb` (our `enable-adb` patch; the vendor has it off as `T90adb`) | ADB | the way in | 3.8–4.25 | `v1-adb`, right after the drivers |
| `S92_03_start_music_player` | mounts the card, starts the player | | 4.05–4.40 | `v1-ui` |
| `S80_bt_init` → `bt_init` | Bluetooth firmware and daemons | Bluetooth | 5.87–13.99 | when Bluetooth is first used |

**A danger that goes away:** the vendor's `mount_ubifs.sh` runs `flash_erase`
on all of `/usr/data` when it cannot attach or mount it. One bad mount wipes
settings, player and keys. `v1-data` never erases: it tries read-write, then
read-only, then an empty 8 MB RAM disk so that the player still starts. (The
recovery system still has the vendor's script, as at every flash so far.)

## The new start-up

All of it is in `firmware/os/rootfs/`, in shell, but for `v1-boot`: the panel only
shows what a program tells it to (`FBIOPAN_DISPLAY`), and a shell cannot.

| File | Job |
|---|---|
| `etc/init.d/rcS` | the whole start-up, in order: `v1-guard`, nodes, `/usr/data` and the picture beside the drivers, ADB, player, then the radio driver 3 s later |
| `etc/init.d/rcK` | clean power-off: stops the player and radios, unmounts the card and `/usr/data` |
| `usr/bin/v1-guard` | the way back after a bad flash, see "If a flash goes bad" |
| `usr/bin/v1-adb` | ADB gadget. A second attempt 20 s after power-on covers a driver that hangs |
| `usr/bin/v1-data` | mounts `/usr/data`, never erases |
| `usr/bin/v1-boot` | the picture at start-up, see "What the screen shows". The one C program (`firmware/os/v1-boot.c`, 7.5 KB) |
| `usr/bin/v1-radio` | `load` Wi-Fi driver; `bt` starts Bluetooth once; `bt-wait` also waits until it is ready |
| `usr/bin/v1-ui` | runs the launcher and the installed player. Uses the spare `/usr/bin/v1-player` if the installed one is missing, or crashes within 20 s |
| `usr/libexec/v1os/*` | stand-ins for `wpa_supplicant` and `bluetoothctl` that call `v1-radio` first, so today's player works unchanged |

- The start-up writes its own times to `/run/v1-boot.log`.
- `/usr/data/disableadb` is **ignored** on purpose: ADB is the way in when the
  player fails.
- The launcher keeps the name `/usr/bin/hiby_player.sh`, since our tools use it.
- Removed vendor files are listed in `firmware/os/remove.txt`. Besides the
  scripts above: HiBy's player and its resources, AirPlay (`shairport`), DLNA
  (`dmrd`) and a second Bluetooth stack (`bsa_server`).

**Gain:** the player starts at 2.9 s instead of 4.40 s (measured). Calculated,
not measured: roughly 13 MB RSS stays free
until Bluetooth is used (bluealsa 4.0, `sys_server` 3.3, bt-agent 3.2,
bluetoothd 3.0; shared pages are counted more than once, so the real figure is
lower). Most of the remaining time is the drivers.

## What the screen shows

On the V1 since 2026-12-26 19:31 (nobody has looked at the first seconds yet; the
starts were read over ADB). Before: a black screen with "V1", then
the player's own start screen.

- When the player ends it draws Home as the next start will find it, with the
  song to go on with, and keeps the pixels in `/usr/data/player/boot.raw`
  (`ui_boot_save`, 150 KB, written only when it changed).
- `v1-boot` shows it as soon as the panel is there. The clock and the battery are
  blank, and the help bar says STARTING.
- A line over the help bar grows with the real steps: one for each driver, one
  for `/usr/data`, one for the player (`/run/v1-step`). If a driver hangs, it
  stops there.
- The player draws no start screen of its own then (`/run/v1-picture`). Its first
  picture is Home, the same to the pixel between the top row and the help bar.
- For this `/usr/data` is mounted beside the drivers, not after them. It needs
  none of them. The player still waits for both.
- First start, or no readable picture: `/etc/v1-boot.raw`, Home with empty cards.
  If `v1-boot` cannot run: the same as a JPEG, the old way.
- After a crash or a pulled battery the picture is that of the last clean end.

## Build and check

```bash
sh firmware/os/build.sh STOCK.upt PLAYER BOOT OUT.upt      # BOOT: make boot in player/
python3 -I firmware/os/check.py STOCK.upt PLAYER BOOT OUT.upt
sh firmware/tests/test_os_scripts.sh
```

`STOCK.upt` is the vendor's 1.3 package and `PLAYER` is `player.v1`. The current
image is `work/firmware/v1.3/own-os-2/v1.upt` (git-ignored), 23,324,672 bytes,
md5 `723eaa4a1061c34dd80c52566ee65421`. `own-os-1` has no `v1-guard`: do not use it.

Results, 2026-12-25:

| Check | Result |
|---|---|
| MD5 chain, kernel identical to the vendor's, compatibility file present | ok |
| Root file system fits mtd2 | 19,197,952 of 47,185,920 bytes (vendor's: 35,778,560) |
| Only the listed files removed, only ours added | ok |
| The other 2344 entries: contents, mode, owner, links | identical |
| 224 ELF files: every library they had is still there; newest glibc symbol 2.19 (V1 has 2.22) | ok |
| Start-up scripts against a fake root, in macOS sh, dash and BusyBox ash | pass |
| Four programs asking for the radio at once | one driver load, one Bluetooth start |
| Same checker on our current image, which must fail | fails, as it should |

**Not run:** the MIPS programs under QEMU (it is not installed; it would need a
download). QEMU could show that the programs load. It could not show the
drivers, the screen or the sound.

## Results on the V1 (flashed 2026-12-25 04:18)

`own-os-2` was flashed over ADB from the exFAT card, with the owner's yes.
From the reboot command to ADB in the new system: 33 s. All of this was read
over ADB; nobody has listened yet.

| Check | Result |
|---|---|
| Boots, player on screen | yes (frame buffer read back) |
| Player start, seconds after the kernel | 2.96 first start, 2.88 second (before: 4.40) |
| Reboot command to ADB | 8 s |
| `v1-guard` | set to recovery at 0.9 s, `ota:kernel proven` after the 20 s; the second start wrote nothing |
| Card | mounted, writable |
| Wi-Fi | connects by itself on both starts |
| FLAC 48 kHz | plays, position moves in real time, also while Bluetooth starts. Not heard |
| Bluetooth | off after start; `v1-radio bt-wait` brings it up, radio powers on, a scan finds devices |
| Clean unmount | yes: `UBIFS recovery needed`, seen at every start before, is gone after a reboot |
| `poweroff` | ADB gone after 1 s and it stayed away. Screen not seen |
| Kernel log against the old image | no new kind of error |

## The alpha on the V1 (flashed 2026-12-26 19:30)

Made with `firmware/make-image.sh` out of the release zip, flashed with
`firmware/flash.sh`, md5 `51288d7f0f74bf48ae95c86b404342d6`.

| Check | Result |
|---|---|
| Reboot command to ADB in the new system | 33 s |
| Player start, seconds after the kernel | 2.63 |
| `v1-guard` | `ota:kernel proven` within 44 s |
| Settings, play counts, card, Wi-Fi | there, joined by itself |
| A second restart | comes up the same |

## What is unproven

1. That `v1-guard` leads back to recovery after a really bad start. Its writes
   work; no start has failed yet.
2. Bluetooth started from the player's own menu, and sound on a headset.
3. Song titles on Bluetooth headsets without `sys_server`.
4. Long use: hours of playing, battery, card swaps.

The Bluetooth LE scan opens the chip directly, so Bluetooth Radar runs
`/usr/bin/v1-radio bt-wait` first (tried on the V1 2026-12-25: ready after
12.6 s).

## The kernel is rewritten

The update package holds a kernel and a root file system, and the recovery
system writes both. The kernel is the vendor's own, byte for byte, as in every
update we have flashed since 2026-12-01.

A package without the kernel is not a clean way out. Read from `recoveryd`: it
waits for the kernel to be reported as done, reboots after its 600 s limit,
finds the package on the card and starts again, until the card is pulled.

## If a flash goes bad

The boot loader has no fallback of its own: it keeps no count of failed starts
(read from the dump of mtd0). **So the image brings its own, `v1-guard`, and
nobody has to hold a key.**

1. After every flash the recovery system writes a plain `ota:kernel` into the
   boot selector. That marks the image as new.
2. The very first thing `rcS` does in a new image is set the selector to
   recovery, before any driver loads.
3. When the same player has run for 20 s and ADB is up, the selector goes back
   to normal, marked as proven. From then on no start writes to it.
4. If the start hangs before that, **switch the V1 off and on** and it is in
   recovery.
5. A clean power-off while the player runs also sets it back to normal.

This works because the boot loader compares only the first 11 characters. It
writes block 0 of the partition named `ota` and nothing else. Tested against a
fake root. On the V1 steps 1 to 3 were seen on 2026-12-25; **step 4 was not,
because no start has failed**.

In recovery, read from the code of `recoveryd`:

- With `v1.upt` on the card it installs that. **After a flash this is still the
  image that just failed**, so put a fixed build there with a card reader first.
- With no package it gives up after its countdown (11 tries) and starts the
  main system again (seen on the V1, 2026-12-25). `v1-guard` then arms and
  proves itself once more.
- It sets the selector to recovery just before it writes, so a power cut during
  the write leads back into recovery. mtd3 and mtd4 are not touched.

| What you see | Do |
|---|---|
| Player missing, ADB works | Fix it over ADB. No flash |
| Black screen, no ADB after 60 s | Put a fixed build on the card as `v1.upt`, switch off and on |
| No fixed build yet | Same, with the last image before this one (`mod-player-exfat`, md5 `656524e965ba295ee5c2d79c664fbb6c`) |
| Off and on does not reach recovery | Hold Volume Up, press Power |
| Volume Up does not either | Serial console: root shell if the kernel starts. Needs the case open; UART pads not located yet |
| Boot loader damaged | Boot-ROM USB. Not worked out for the V1. The update never writes the boot loader |

**What `v1-guard` does not cover:** a failure before `rcS` runs, meaning the kernel,
mounting the root file system, or BusyBox init. The kernel, BusyBox and
`inittab` are the vendor's, unchanged, and the root file system has the same
format as before.

**A second way in: hold Volume Up, then press Power** (seen by the owner,
2026-12-25: the recovery screen, counting down with no package on the card).
The boot loader does this before any system starts, so it also covers a failure
before `rcS`. Next held at power-on gives a normal start.
