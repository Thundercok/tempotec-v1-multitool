# Hardware notes: TempoTec Variations V1

Mark each entry **confirmed** (observed on this unit, with how) or
**unconfirmed** (from a third-party source or an inference).

## Confirmed

### USB, 2026-12-01 (macOS `system_profiler` / `ioreg` / `diskutil`)

| Field | Value |
|---|---|
| VID:PID | `22e1:0101` |
| bcdDevice | `0x0100` |
| Speed | 480 Mb/s (USB 2.0 High Speed) |
| Serial | none reported |
| Product string | none at device level ("Unnamed Device"); the interface info carries "USB 2.0 Hub", which looks like a leftover from a vendor SDK, so **don't match on it** |
| Configurations | 1 |
| Interfaces | 1: class `08` / subclass `06` / protocol `50` (Mass Storage, SCSI, Bulk-Only) |
| SCSI media name | `V1 U-DISK` |
| Exported medium | microSD card only (124.7 GB FAT32, label `NO NAME`). Internal flash is **not** exported |

No CDC-ACM, ADB, MTP or vendor interface is visible in normal mode, so the
device offers no software path in over USB as it ships.

Later the same session the volume disappeared while the device stayed
enumerated with the same `22e1:0101` (new IORegistry entry, so it
re-enumerated). Probably the player left USB-storage mode. **Match on
VID:PID, not on the presence of a disk.**

### From a root shell (ADB, enable-adb 1.3 build), 2026-12-01

| Item | Value | Source |
|---|---|---|
| Kernel | `4.4.94+ #120 PREEMPT Tue Oct 13 19:21:28 CST 2026` (the 1.3 kernel) | `/proc/version` |
| Serial console | **`ttyS2` at 3,000,000 baud 8N1** | `/proc/cmdline` |
| RAM | 64 MB (`mem=64M@0x0`), ~57 MB to Linux, ~23 MB available with the player running | `/proc/cmdline`, `free` |
| Flash | NAND (`flashtype=nand`), 7 MTD partitions, 125 MiB in total, 128 KiB erase blocks | `/proc/mtd` |
| Root | `root=/dev/mtdblock_bbt_ro2` (mtd2), squashfs, read-only | `/proc/cmdline`, `/proc/mounts` |
| `/usr/data` | UBIFS on `ubi1_0` (mtd6 `userdata`), mounted `sync` | `/proc/mounts` |
| ADB gadget | `18d1:d002`, product `composite-adb`, serial `ingenic_2233`, **12 Mb/s** (full speed) | `system_profiler` |
| adbd | old Ingenic build: `shell` and `pull` work, `exec-out` does not; long shells drop with `error: closed` now and then | observed |

| mtd | Name | Size | Role |
|---|---|---|---|
| 0 | `uboot` | 512 KiB | bootloader |
| 1 | `kernel` | 5 MiB | main OS kernel |
| 2 | `rootfs` | 45 MiB | main OS rootfs (running) |
| 3 | `kernel2` | 5 MiB | recovery kernel |
| 4 | `rootfs` (same name as mtd2) | **24 MiB** | recovery rootfs: too small for the 35.7 MB main rootfs |
| 5 | `ota` | 512 KiB | boot selector, `ota:kernel` padded with spaces |
| 6 | `userdata` | 45 MiB | UBIFS, `/usr/data` |

### Writing large files over USB storage mode, 2026-12-01

Copying a 40 MB `.upt` to the card through the V1 failed three times: the
volume dropped mid-write, and one "complete" `dd` left a 0-byte file after
remount. The same card in a USB 3 reader (5 Gb/s link) first wrote at only
~100 KB/s, then, an hour later, wrote the same 40 MB in 2 s. So the card is
sometimes very slow (worn, or busy with internal garbage collection), and the
V1's USB drops may be host timeouts during such phases. Cause not settled. Use
a card reader for firmware files, and always read back the md5 after a remount.

### microSD contents written by HiBy OS

- `.temp/most_played.db`: SQLite 3, written by SQLite 3.12.2. This version
  hints at the age of the userland on the device (SQLite 3.12.2 dates from 2016).
- `screensavers/`: empty folder created by the firmware.
- `Android/`, `LOST.DIR/`: left over from an Android phone that used the
  card earlier, so they don't tell us anything about the V1.

## Unconfirmed

| Claim | Source | How to confirm |
|---|---|---|
| SoC is Ingenic X1600 family (firmware confirms X1600; E variant / 64 MB RAM still unconfirmed) | [HiFi Oasis review](https://www.hifioasis.com/reviews/tempotec-variations-v1-review/), kernel module names | Read the chip marking after opening the case |
| DACs: 2× Cirrus Logic CS43131 | same review | Chip markings |
| Ingenic boot-ROM USB boot mode is reachable | general Ingenic behaviour ([thingino wiki](https://github.com/themactep/thingino-firmware/wiki/USB-Boot-Mode)) | Find the boot-select pin or button combo, look for a new USB ID with vendor `a108` |
| Firmware update is a HiBy `.upt` placed on the SD card root | other HiBy OS players | Get the official V1 firmware, run `binwalk` |

## Open questions

Answered by [firmware.md](firmware.md) (2026-12-01, firmware 1.2):
- ~~Is the `.upt` signed?~~ No, MD5 only.
- ~~Kernel has `cdc_acm` / `usbserial`?~~ No. `usbhid` + `hidraw` are present.
- ~~libc?~~ glibc 2.22, MIPS32r2 o32.

Still open:
1. Where are the UART2 pads? (Baud rate known: 3 Mbaud, `ttyS2`. inittab gives a root shell on the console. Needs a USB-UART adapter that does 3 Mbaud, e.g. FT232H/CP2102N.)
2. Does the board supply 5 V VBUS on the USB-C port in host mode?
3. Exact DAC part: the firmware loads `codec_cs43198_dual`, while reviews say CS43131.
