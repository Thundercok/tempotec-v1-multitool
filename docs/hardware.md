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
| RAM | 64 MB (`mem=64M@0x0`), ~57 MB to Linux; ~27 MB available with the player running (breakdown below, 2026-12-02) | `/proc/cmdline`, `free` |
| Flash | NAND (`flashtype=nand`), 7 MTD partitions, 125 MiB in total, 128 KiB erase blocks | `/proc/mtd` |
| Root | `root=/dev/mtdblock_bbt_ro2` (mtd2), squashfs, read-only | `/proc/cmdline`, `/proc/mounts` |
| `/usr/data` | UBIFS on `ubi1_0` (mtd6 `userdata`), mounted `sync` | `/proc/mounts` |
| ADB gadget | `18d1:d002`, product `composite-adb`, serial `ingenic_2233`. `system_profiler` once showed **12 Mb/s**, but copies over USB ran at 4.7–5.9 MB/s (`docs/music-sync.md`), which full speed cannot carry, so the link is high speed. Unconfirmed until `cat /sys/class/udc/*/current_speed` is recorded (Tools > USB Inspector shows it) | `system_profiler`, `music-sync.md` |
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

### Memory, input, display and radios, 2026-12-02

Measured on the running `mod-usbmode` build, player idle, ADB connected.

| Item | Value | Source |
|---|---|---|
| Memory | MemTotal 56,936 kB; MemAvailable 27,100 kB; MemFree 1,344 kB; Buffers 16,848 kB + Cached 9,812 kB (reclaimable); AnonPages 7,868 kB; Slab 7,872 kB; no swap (`swapon -a` in inittab finds nothing) | `/proc/meminfo` |
| Biggest process | `hiby_player` (main thread named `system_main_thr`): **RSS 12,064 kB**, VmData 216 MB reserved but not resident, 29 threads | `/proc/1004/status` |
| Other processes | `adbd` 1.7 MB, `sys_server` 1.7 MB, `bt_init` 1.1 MB, `dbus-daemon` 0.9 MB, `brcm_patchram_plus` 0.8 MB, shells ~1 MB each | `VmRSS` |
| Fragmentation | free blocks by order 0–14: `8 14 8 2 0 1 0 0 1 0 0 0 0 0 0`. Nothing above order 8 (1 MiB), so the audio driver's order-11 (8 MiB) buffer cannot be found after boot | `/proc/buddyinfo` |
| Buttons | 6. ADC ladder on channel 0 (`keyboard_adc.ko`): `KEY_PLAYPAUSE` 0 mV, `KEY_NEXTSONG` 2200, `KEY_VOLUMEUP` 1750, `KEY_VOLUMEDOWN` 1115 (±100). GPIO (`keyboard_gpio_add.ko`): `KEY_POWER` PC31 active-low, `KEY_PREVIOUSSONG` PC28 active-high. Both wake the device | `module_driver/keyboard_*.sh` in the rootfs |
| Display | ST7789, 8080 8-bit bus (`lcd_st7789_8080_8bit`), mode `U:240x320p-60`, 16 bpp, stride 480, virtual 240×640 (double buffer) on `/dev/fb0` | `/sys/class/graphics/fb0`, `lsmod` |
| Touch | `cst8xx_touch` (Hynitron CST8xx) | `lsmod` |
| Wi-Fi/BT | Broadcom/Cypress **BCM43438 A1 / CYW43438** (AP6212A-class module) on SDIO, FullMAC driver `cywdhd`; Wi-Fi firmware `fw_bcm43438a1.bin`, BT patch `BCM4343A1_*.hcd` loaded by `brcm_patchram_plus`. The kernel log also prints "Adding CYW43364 firmware … by CIS" | `/lib/firmware`, `dmesg`, `lsmod` |
| DAC driver | `codec_cs43198_dual`, behind `sa_sound_hbc3000`. Despite the name, the two DACs are **CS43131** (next section) | `lsmod` |
| Battery | `axp2101` PMIC, `cw2015` fuel gauge | `lsmod`, `dmesg` |

The `AIC_POWER` / `aic_combo` strings in `sys_server` are for other HiBy
models' radio chips; `soc_aic` here is Ingenic's audio interface (AIC), not
an AICSemi radio.

What this means: the player is not what fills RAM. Replacing it would free
about 10 MB at most. The tight resource is **contiguous** memory, not total
memory.

### DACs and headphone detection, 2026-12-02

Read over `/dev/i2c-3` (bit-banged, `cs43198_i2c_bus_num=3`) with
`work/tools/csreg.c`, while Rockbox played.

| Item | Value |
|---|---|
| DACs | two codecs, at `0x30` and `0x33` on i2c-3. Device ID registers `0x010000..2` read `43 13 10` on both: **Cirrus CS43131**, as the reviews say, not CS43198 |
| Register access | 24-bit address, then one more byte, then data (the layout of Linux `cs43130.c`). After a write without that byte, unpadded reads returned `00` until a padded read. Why is **unconfirmed** |
| HP Detect `0x0D0000` | `0x04` while Rockbox played (the reset default in Linux `cs43130.c`) |
| HP detect wired? | **Unconfirmed, looks like no.** With `HPDETECT_CTRL` set (`0xC4`), HP Status `0x0D0001` read `0x20` on both codecs at every reading, including a 3-minute watch from 03:55:32 in which the user said they had moved the plug (times and count not recorded). Interrupt Status 1, read on `0x30` only, gave `0x60` once and then `0x20`. The meaning of the HP Status bits was not checked against a datasheet, and the `INV` bit was not tried. Set back to `0x04` afterwards |
| `/sys/class/switch/headset/state` | always `1`: `sa_sound_switch.ko` is loaded with `sass_headset_det_gpio=-1` and an ADC window of 0–3300 mV |
| Other signals | `/dev/jz_adc_aux_0..3` showed no clear difference between an unplugged reading and later plugged ones. **GPIO not compared properly:** one snapshot of ports A-D whose plug state is unknown, against plugged ones. No interrupt named for a jack in `/proc/interrupts` |

Closed on 2026-12-26: the V1 has no jack signal. ADC 2 stayed flat and every
GPIO of ports A–D, sampled about 8 times a second, did not change with the
plug (`docs/earphones-plan.md`). The player does not pause when the earphones
come out, and cannot.

### Writing large files over USB storage mode, 2026-12-01

Copying a 40 MB `.upt` to the card through the V1 failed three times: the
volume dropped mid-write, and one "complete" `dd` left a 0-byte file after
remount. The same card in a USB 3 reader (5 Gb/s link) first wrote at only
~100 KB/s, then, an hour later, wrote the same 40 MB in 2 s. So the card is
sometimes very slow (worn, or busy with internal garbage collection), and the
V1's USB drops may be host timeouts during such phases. Cause not settled. Use
a card reader for firmware files, and always read back the md5 after a remount.

### Card reset during `adb push` of `.rockbox/`, 2026-12-02

`archive/rockbox/v1_rockbox.sh push` (as it was then) copied the Rockbox data folder
(a few thousand small files) to `/usr/data/mnt/sd_0/.rockbox` over ADB. Partway through, the
kernel log showed 221 × `error -1 sending status command`, then `Problem
switching card into high-speed mode`, a card reset, `FAT-fs:
fat_get_cluster: invalid cluster chain`, and the volume was remounted
read-only.

On the Mac, `fsck_msdos -n` found every error inside `/.rockbox`: subfolders
pointing at free or garbage clusters, hundreds of garbage entries in
`/.rockbox/wps`, and one cross-linked cluster. Then fsck crashed (`trace
trap`) before checking the rest. Repair, without letting anything walk the
garbage tree:

1. `firmware/tools/fat_drop_entry.py /dev/rdisk4s1 .rockbox --write BACKUP` set the
   first byte of the root entry's two records (long name `.rockbox`, short
   name `ROCKBO~1`) to `0xE5`. The original sector is kept in the backup.
2. `fsck_msdos -n` then reported only 242 orphaned clusters (7.6 MB), and
   Phase 2 found no errors anywhere else.
3. `fsck_msdos -y` freed those 242 clusters. A re-check was clean: 2398
   entries, 738666 free clusters.
4. After remounting, `v1.upt` still matched its stored md5.

Decoding the music with `ffmpeg -err_detect crccheck+bitstream` (stopped
after 417 of 2174 files) found **10 damaged FLAC files**, all copied to the
card on 2026-11-24. The damage reads back the same every time. In `Toby Fox -
Snowy.flac`, 7 frames are broken. Two of them sit in blocks of exactly 32 KiB
of zeros, both sector-aligned and both starting 17408 bytes (34 sectors)
into a cluster. An encoder does not produce that. A flash controller that
has lost the mapping for a block, and returns zeros for it, does. List of
files in `work/logs/20261202_card_decode_check.txt` (not in git).

So the likely cause of all three problems (the USB storage failures, this
reset, and the once very slow writes in a USB 3 reader) is **the card
failing**, not the V1's SD host. Likely, not confirmed: no second card has
been tried yet. Don't write to this card again. Run Rockbox from a new card,
and copy `.rockbox/` to it from a card reader (`archive/rockbox/v1_rockbox.sh card`).
If the new card also fails in the V1, the cause is the V1.

### microSD contents written by HiBy OS

- `.temp/most_played.db`: SQLite 3, written by SQLite 3.12.2. This version
  hints at the age of the userland on the device (SQLite 3.12.2 dates from 2016).
- `screensavers/`: empty folder created by the firmware.
- `Android/`, `LOST.DIR/`: left over from an Android phone that used the
  card earlier, so they don't tell us anything about the V1.

### 24-bit sound (tried on the V1, 2026-12-25)

| Item | Value |
|---|---|
| Format | `hw:0,0` takes **`S24_LE`** and `S16_LE`, not `S32_LE` (format mask `0x44` in `soc_aic.ko`) |
| Rates played in 24-bit | 44.1, 48, 96 and 192 kHz, each at the file's own rate (`hbc3000_set_samplerate` in `dmesg`) |
| Speed | 22.06 s of music in 22.07 s, so the samples are read at the right width |
| Load, screen on | 6% CPU at 44.1 kHz, 9% at 96, 14% at 192. Screen off at 48 kHz: 4% |

Played with the volume at 0: how it sounds was not checked.

### USB DAC beside ADB (tried on the V1, 2026-12-27)

Test: add the kernel's `uac_sa` function to ADB's gadget `adb_demo` (class
`0xEF/2/1`), rebind, read `/dev/uac_sa` with `dd`, play a 1 kHz tone from the Mac
with `ffmpeg -f audiotoolbox`, then take the function out and rebind. Script and log:
`reports/evidence/usbdac-20261227/`, run twice.

| Item | Seen |
|---|---|
| Link speed | **high speed** (`/sys/class/udc/*/current_speed`). The 12 Mb/s in the table above was not seen this time |
| Kernel | `uac_sa` is built in: HiBy's function on top of `f_uac2`, char device `/dev/uac_sa` (major 247) with `uac_read` and `uac_ioctl`; `f_hid` is built in too |
| ADB | stays up beside the DAC; both times the function came out on its own after the test and ADB came back |
| Mac | lists "composite-adb" as a 2-channel output and picked **44.1 kHz**, although `c_srate` was set to 48000 (the default `c_srate` reads 64000) |
| `read()` before the Mac streams | fails with `EPERM` |
| `read()` while the Mac streams | plain PCM, no ioctl needed: stereo **32-bit little-endian frames, 16-bit sample in the upper half**, low 16 bits zero |
| Tone check | 44.10 samples per cycle for 1 kHz, so 44.1 kHz; L = R; peak 2896 |
| `dd` | stopped after 64 KiB of the 1 MiB asked for: a read returned 0 while the tone was still playing |

Second run, same day: `uacprobe.c` on the V1 while `coreaudio.swift` on the Mac
switched the rate. The protocol was first read from the 1.3 kernel
(`uac_sa-kernel-1.3.dis`, addresses from `/proc/kallsyms`).

| Item | Kernel says | Seen |
|---|---|---|
| `open` | one reader at a time (`EBUSY`) | - |
| `ioctl(fd, 1, u32[3])` | `{kind, rate, 32}`; kind is 1, or 2 when one byte of the device is 4 (not understood) | rate followed 44100 → 48000 → 96000 → 192000 at once; kind 1 each time |
| `ioctl(fd, 0, int*)` | 1 when the ring buffer is at least half full | always 0 while drained quickly |
| `read(fd, buf, n)` | -1 (`EPERM`) when there is no buffer, `n` is over half of it, or the rate just changed; 0 when fewer than `n` bytes wait; never blocks | `EPERM` before the first stream; **0, not an error, after the Mac stops** |
| Byte rate | - | 352 kB/s at 44.1, 385 kB/s at 48, 770 kB/s at 96, 1536 kB/s at 192 kHz: 8 bytes per frame at the reported rate |
| Default rate | `afunc_disable` resets the rate to 44100 and 16 bits | why the Mac starts at 44.1 kHz: it keeps the device's current rate. `c_srate` is not used for this |
| Offered to the Mac | - | 32, 44.1, 48, 88.2, 96, 176.4, 192, 352.8, 384 kHz; 16-, 24- and 32-bit; the Mac chose 16-bit |
| Conversion | `audio_copy_16to32`, `24to32`, `32to32`: the reader always gets 32-bit frames | - |

Still open: whether the driver's feedback keeps the computer's clock in step with
the DAC over minutes (`agdev_feedback_complete`, `dynamic_feedback`), the size of
the ring buffer (4096-byte reads work), and whether `hw:0,0` plays 352.8 and
384 kHz.

Third run, same day (`uacpump.c` + `firmware/tools/device/v1-usbdac`):

| Item | Seen |
|---|---|
| Output | Real music from the Mac played cleanly through the headphone jack at **44.1 kHz, 24-bit** (`S24_LE`) |
| Drift (12+ min continuous) | 44083–44134 Hz (512-frame read granularity), **0 empty reads, 0 errors, 0 underruns**, `ring>=half` steady at `10/10 s` |
| Volume | Controlled via `/tmp/uacpump.vol` (`audio_set_volume`, 8/20 = -36 dB -> 11/20 = -27 dB confirmed); macOS volume keys do not control `uac_sa` |
| In the player | `player/src/usbdac.c` and `v1-usbdac gadget-on/off`; built and tested on a computer, not run on the V1 yet |

Fourth run, 2026-12-29 (`reports/evidence/usbdac-20261229/`: the Mac plays a frame counter at
-96 dB, `uaccheck` on the V1 looks at every sample; volume 0, 44.1 kHz, 24-bit, 40 s):

| Item | Seen |
|---|---|
| Start | The DAC takes about 0.6 s to open. The first 7233 frames (0.16 s) came through, then **19913 frames (0.45 s) were missing**: the kernel's ring had run over |
| 2 s later | 33 frames missing once more; the ring stayed at least half full from then on |
| After that | 0 missing in the 1.49 million frames that followed, 0 underruns |
| macOS | makes the V1 the default output by itself as soon as it appears |

The averages of the third run could not show this. `usbdac.c` and `uacpump.c` now throw away
what waited while the DAC opened. The same count with that, by `uaccheck` with `DRAIN=1`:

| Item | Seen |
|---|---|
| 30 minutes | 0 missing in 80.6 million frames, 0 underruns, ring at least half full all the time. It began while the Mac still played its own sound there, so its start says nothing |
| Four starts with the DAC closed | 0 missing, 0 underruns, each about 0.65 s after the first sound was sent |
| 10 minutes after such a start | 0 missing, 0 underruns; the ring begins nearly empty and is half full after about 5 min |

The V1 left the Mac's USB bus before the fixed one could run. It was not `v1-usbdac off`: the
black box has "Computer gone" at 19:51:11, while the trial was still on and before its timer.
Charging stopped with it, for the V1 then ran on its battery and "Auto off, after 10 min"
switched it off at 20:01:11 (the time of `boot.raw`). So the cable lost its contact or its power.

## Unconfirmed

| Claim | Source | How to confirm |
|---|---|---|
| SoC is Ingenic X1600 family (firmware confirms X1600; E variant / 64 MB RAM still unconfirmed) | [HiFi Oasis review](https://www.hifioasis.com/reviews/tempotec-variations-v1-review/), kernel module names | Read the chip marking after opening the case |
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
