# Firmware analysis: TempoTec V1 firmware 1.2

Analysed 2026-12-01 from the official download. Files are kept in
`work/firmware/v1.2/` (gitignored); only hashes and findings are kept here.

## Source

| File | Size | Hash |
|---|---|---|
| `v1.upt` | 39,907,328 B | md5 `d3301d3930309b5433331a2aed741652` (matches vendor `v1_md5.txt`), sha256 `9f929a92319a05a81bbd16cbf0fb8a886a9bb2def192f5a6786b6ea7032fa05d` |

From the Google Drive folder `TempoTec_V1_1.2_202603261850`, linked from
<https://www.tempotec.net/pages/firmware-download>. The vendor MD5 file names
the build path `output/v1/images/v1.upt`, which is Buildroot's layout.

## `.upt` container

ISO 9660 image (volume `CDROM`). Unpack with `python3 -I firmware/tools/upt_unpack.py`.

```
ota_config.in                         current_version=0
ota_v0/ota_update.in                  per image: img_type, img_name, img_size, img_md5
ota_v0/ota_md5_<name>.<image md5>     MD5 of each 512 KiB chunk, one per line
ota_v0/<name>.<NNNN>.<prev md5>       chunk NNNN; suffix = MD5 of chunk NNNN-1
                                      (chunk 0000 carries the whole image's MD5)
ota_v0/ota_v0.ok                      a single newline
```

| Image | Size | MD5 | Type |
|---|---|---|---|
| `xImage` | 3,731,520 B, 8 chunks | `53e35f94ce4bb25240a5a68915ab72ff` | u-boot legacy uImage, self-decompressing MIPS kernel (gzip payload at offset 16992) |
| `rootfs.squashfs` | 35,762,176 B, 69 chunks | `b628db74f03856c8a236eedaf37e04e2` | SquashFS 4.0, lzo, 3571 inodes |

**No signature.** Integrity is MD5 only, so a modified rootfs can be
repackaged by recomputing the MD5s. Sonix (community firmware) relies on this.

## Kernel

- `Linux version 4.4.94+ (zcz@androidserver3) (gcc 5.2.0, Ingenic r3.2.1-gcc520 2017.12-15) #36 PREEMPT Thu Mar 26 18:47:48 CST 2026`
- No embedded config (`IKCONFIG` absent). The driver list below comes from kernel strings, so it is strong evidence rather than proof.
- Loadable modules work: vermagic `4.4.94+ preempt mod_unload MIPS32_R2 32BIT`.

| Driver | Present | Meaning for this project |
|---|---|---|
| `dwc2` (USB OTG controller) | yes | host mode possible |
| `usb-storage`, `usbhid`, `snd-usb-audio` | yes | host mode is really used (USB DAC out) |
| `hidraw`, `uinput` | yes | an ESP32 that enumerates as a USB HID device can exchange raw reports |
| `cdc_acm`, `usbserial`, `ch341`, `cp210x`, `ftdi_sio`, `pl2303` | **no** | a USB serial coprocessor will not get a `/dev/ttyACM*` without building a module |
| `usbnet`, `cdc_ether`, `rndis` | no | no USB networking |
| `spidev` | no | no userspace SPI on the SoC |
| `i2c-dev` | yes | userspace I2C exists |

## Root filesystem

- glibc **2.22** (`libc-2.22.so`), BusyBox, Buildroot-style tree.
- Board drivers in `/module_driver/` (each `.ko` + `.sh`): `cywdhd` (Cypress/Broadcom
  Wi-Fi), `codec_cs43198_dual`, `x1600_tempotec_v1_sound_card`,
  `lcd_st7789_8080_8bit`, `cst8xx_touch`, `axp2101` (PMIC), `cw2015` (fuel gauge),
  `leds_sgm31324_add`, `keyboard_adc` / `keyboard_gpio_add`.
- Daemons: `hiby_player` (UI and player), `bsa_server` + `hciattach` (Broadcom
  BSA Bluetooth stack), `wpa_supplicant`, `adbd`.
- `/etc/inittab`: `console::respawn:-/bin/sh`. **A serial console gives a root
  shell with no login.**
- ADB: `/etc/init.d/T90adb` exists but `rcS` only runs `S??*`, so ADB is off in
  stock firmware. When started it runs `S440adb` (configfs + FunctionFS gadget
  `18d1:d002`; the `android_usb` path `S310adb` is not used because this kernel has no
  `android_usb`) and can be blocked by `/usr/data/disableadb`. Renaming
  `T90adb` → `S90adb` in a repacked rootfs should enable it.
- Init order: `S10mdev`, `S11module_driver_default`, `S21mount_ubifs`, `S30dbus`,
  `S39_recovery.recovery`, `S40network`, `S43wifi_bcm_init_config`,
  `S50sys_server`, `S80_bt_init`, `S92_03_start_music_player`.

## On-device updater (`/etc/ota_bin/`)

- `hiby_player` mounts `<sd>/<name>.upt` (kernel has iso9660) and runs
  `local_ota_update.sh <mount dir>`.
- Version check is commented out (`# exit 2`), so reflashing version 0 is accepted.
- Requires `ota_v0/ota_v0.ok`. Then, for each image, walks the hash chain
  (`<name>.<NNNN>.<pre_md5>`, comparing against line N of the MD5 list) and writes
  through `flash_erase` + `nandwrite` (raw NAND, MTD).
- **A/B slots**: `kernel`/`rootfs` and `kernel2`/`rootfs2`. The update goes to
  the inactive slot, and `mtd_write_str ota ota:<slot>` flips the active slot
  afterwards. Pack the kernel and the rootfs together.
- `/etc/ota_info`: `ota_version=0`, `ota_site=/data/autoupdate/autoupdate` (network OTA).

## Repacking (`firmware/tools/upt_pack.py`)

- `unsquashfs -pf` dumps the rootfs as a pseudo file (owners, modes, setuid,
  data) and `mksquashfs -pf` rebuilds it without root. With the stock
  parameters (`-comp lzo -b 131072 -no-tailends -mkfs-time 1774522236`, xattr
  flag left at default) the rebuilt 1.2 rootfs is **byte-identical** to stock.
- An unpatched repack's ISO has the same 83 entries with identical contents as
  stock (ISO bytes differ: xorriso vs genisoimage). Volume `CDROM`, system `LINUX`,
  Rock Ridge + Joliet as in stock.
- Patch `enable-adb` renames `etc/init.d/T90adb` → `S90adb`. Verified 2026-12-01:
  kernel identical, rootfs listing differs only in that name, file content
  unchanged. Output rootfs md5 `2c4daa80ca33b467ba211e4b8a5644de`.

Patch `usb-mode-menu` (2026-12-01) changes `{"usb_mode":0}` to `{"usb_mode":1}`
in `usr/resource/set_functions.json`, the player's per-model list of menus.
That shows System settings > "USB device mode" (Storage / Audio / Dock), which
the V1 hides. `{"usb_mode":0}` occurs exactly once in the rootfs, and a
same-length change keeps the pseudo file valid. Built with `enable-adb`:
file list differs from stock only in `S90adb`, kernel identical. Rebuilding
`enable-adb` alone after the patch refactor still gives rootfs `13b0a5e4…`.

ADB caveat (seen on device, see `recovery.md` Step 4): ADB, USB storage and USB DAC share one UDC,
and the vendor's `adbon`/`adboff` treat ADB and storage as exclusive. With
`S90adb` at boot, expect USB storage and USB DAC not to work until `adboff`.
Details and the flash plan: [recovery.md](recovery.md).

## Firmware 1.3 (the version on this unit)

Not on TempoTec's download page (it lists 1.2 as newest); 1.3 shipped as an
OTA. Copy taken 2026-12-01 from the Sonix repo
(`sonix-packer/firmware-input/v1.zip.part1` + `.part2`), kept in `work/firmware/v1.3/`.

| File | Size | Hash |
|---|---|---|
| `v1.zip.part1` / `.part2` | 18,191,074 B each | sha256 `cae3f02b…cdbf15` / `9129833f…6735d` (match Sonix's README) |
| `v1.upt` | 39,925,760 B | md5 `91fd8a5f4772c2c4a0e4456a77bda8bc`, sha256 `ee35ecbf2635463671aa14ffb492880ff8430699987c8c19d0991a3fbdc97530` |
| `xImage` | 3,731,520 B | md5 `15eb90c0c6dac97c910ef1525b1e1543` (new kernel) |
| `rootfs.squashfs` | 35,778,560 B | md5 `2b46783fb4f2b0b12d3a677a16246cfc` |

The hashes come from a third party, so they only show the download is intact.
Independent check: the container format, `ota_config.in`, `ota_update.in`
layout, `etc/ota_bin/`, the ADB scripts, `bootmode.sh`, `inittab`, `rcS` and
the init.d list are all identical to 1.2, and `config.json` says `"version":"1.3"`.

Differences from 1.2 that matter here:
- **New `ota_v0/ota_compatibility.in`**: `compatibility=tempotec_v1_x1600_auto`.
  Nothing in the rootfs reads it, so the reader is probably the recovery OS
  (see `recovery.md`). `upt_pack.py` now copies every such extra `ota_v0/` file
  from the stock package unchanged.
- Rootfs extraction: `unsquashfs -d` on APFS stops early (1015 of 3315 files).
  Use `7z x`.

`upt_pack.py` on 1.3: an unpatched rebuild gives an ISO whose 83 files are all
byte-identical to stock 1.3. `enable-adb` changes only `T90adb` → `S90adb` in
the rootfs, and the kernel is unchanged.

## Corrections to hardware.md

- The SoC is **X1600** (kernel module `x1600_tempotec_v1_sound_card`).
- The DAC driver is named `codec_cs43198_dual`, but the chips are **CS43131**: their device ID registers read `43 13 10` over i2c-3 (hardware.md, DAC registers).
- The V1 **has Wi-Fi** (`cywdhd`, `wpa_supplicant`).
