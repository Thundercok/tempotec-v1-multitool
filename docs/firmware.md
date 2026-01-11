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

ISO 9660 image (volume `CDROM`). Unpack with `python3 -I tools/upt_unpack.py`.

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
  stock firmware. When started it uses the `android_usb` gadget (`18d1:d002`)
  and can be blocked by `/usr/data/disableadb`. Renaming `T90adb` → `S90adb` in a
  repacked rootfs should enable it.
- Init order: `S10mdev`, `S11module_driver_default`, `S21mount_ubifs`, `S30dbus`,
  `S39_recovery.recovery`, `S40network`, `S43wifi_bcm_init_config`,
  `S50sys_server`, `S80_bt_init`, `S92_03_start_music_player`.

## Corrections to hardware.md

- The SoC is **X1600** (kernel module `x1600_tempotec_v1_sound_card`).
- The DAC driver is `codec_cs43198_dual`, not CS43131 as reviews state. Check the chip marking.
- The V1 **has Wi-Fi** (`cywdhd`, `wpa_supplicant`).
