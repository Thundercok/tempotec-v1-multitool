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

### microSD contents written by HiBy OS

- `.temp/most_played.db`: SQLite 3, written by SQLite 3.12.2. This version
  hints at the age of the userland on the device (SQLite 3.12.2 dates from 2016).
- `screensavers/`: empty folder created by the firmware.
- `Android/`, `LOST.DIR/`: left over from an Android phone that used the
  card earlier, so they don't tell us anything about the V1.

## Unconfirmed

| Claim | Source | How to confirm |
|---|---|---|
| SoC is Ingenic X1600E (MIPS, 64 MB LPDDR2) | [HiFi Oasis review](https://www.hifioasis.com/reviews/tempotec-variations-v1-review/) (marked "unconfirmed but most likely") | Read the chip marking after opening the case |
| DACs: 2× Cirrus Logic CS43131 | same review | Chip markings |
| Ingenic boot-ROM USB boot mode is reachable | general Ingenic behaviour ([thingino wiki](https://github.com/themactep/thingino-firmware/wiki/USB-Boot-Mode)) | Find the boot-select pin or button combo, look for a new USB ID with vendor `a108` |
| Firmware update is a HiBy `.upt` placed on the SD card root | other HiBy OS players | Get the official V1 firmware, run `binwalk` |

## Open questions

1. Is the `.upt` signed? (decides Phase 1 path B)
2. Where are the UART pads, and what baud rate?
3. Does the board supply 5 V VBUS on the USB-C port in host mode?
4. Does the kernel have `cdc_acm` / `usbserial`?
5. libc on the device (glibc or uClibc) and its version, which the cross toolchain must match.
