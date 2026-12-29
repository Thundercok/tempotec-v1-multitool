# Recovery and safe flashing

Written 2026-12-01 from firmware 1.2's scripts (`work/firmware/v1.2/rootfs`)
and the Sonix README, then checked on the device the same day (root shell and
a full NAND dump). Each claim says where it comes from.

## What an SD-card update can and cannot touch

From `/etc/ota_bin/local_ota_update.sh` and `ota_local_method.sh`:

- The updater writes only the images listed in `ota_update.in` (`kernel`,
  `rootfs`, optionally `rtos`), each into the **inactive** slot's MTD
  partition (`flash_erase` + `nandwrite`).
- The bootloader, the `userdata` UBIFS (`/usr/data`) and the `ota` partition's
  contents are not part of a `.upt`, so an update cannot overwrite u-boot.
- The slot pointer is written **last**, only after every image has passed its
  MD5 checks and been written (`local_set_next_boot_device`, then
  `touch /tmp/ota_boot_set`). An update that fails or loses power halfway
  leaves the pointer on the old, intact slot.

### Slots

| Partition | Slot A | Slot B |
|---|---|---|
| kernel | `kernel` | `kernel2` |
| rootfs | `rootfs` | `rootfs2` |

The `ota` MTD partition (`/dev/mtd5` in `bootmode.sh`) holds a 256-byte,
space-padded string: `ota:kernel2` selects B, anything else selects A. Read it
with `nanddump` (`mtd_read_str ota` in `ota_utils.sh`).

**Revised 2026-12-01 (evening): slot B is probably a separate recovery OS.**
The scripts alone read like symmetric A/B, but:

- No binary in the 1.2 or 1.3 rootfs runs `local_ota_update.sh`. In
  `hiby_player` the only update strings are `%s/sd_0/%s.upt` and
  `/usr/bin/bootmode.sh Recovery`.
- `ota_bin/` also has `network_main_os_update_recovery.sh` and
  `network_recovery_update_main_os.sh`, and a separate `recovery_version` in
  `/usr/data/.recovery/`.

So the likely SD-update flow is: the player finds `v1.upt` → writes
`ota:kernel2` → reboots into a **recovery OS in `kernel2`/`rootfs2`** → its
updater writes `kernel`/`rootfs` (the main OS) and points `ota` back at
`kernel`. That recovery OS is not in any `.upt` we have, so its checks are
unknown, and it has not been seen running. If this is right, a bad main-OS
image leaves recovery intact.

**Confirmed 2026-12-01 from `/proc/mtd` (`hardware.md`):** mtd4, the "slot
B" rootfs, is only 24 MiB and is named `rootfs` (not `rootfs2`). The 35.7 MB
main rootfs cannot fit there, and the main OS's `mtd_name_to_dev rootfs2`
finds nothing, so the main-OS copy of `local_ota_update.sh` cannot run. Slot B is a
separate recovery OS, and SD updates are applied from it. mtd5 read
`ota:kernel` after the enable-adb update, and the running root is mtd2.

**Confirmed 2026-12-01 from the NAND dump (`work/dump/20261201/`):**

- mtd4 holds a squashfs (lzo, 1897 inodes, ~10 MB used, built
  2026-10-13): Buildroot 2020.02.1 with `S92_03_start_recovery` →
  `/usr/bin/recoveryd` ("Linux recovery updater. Version: 1.0") instead of
  `hiby_player`. Its `etc/ota_bin/` is byte-identical to the 1.3 main OS.
- `recoveryd` mounts `<sd>/<name>.upt` (or `update.upt`) as ISO 9660, reads
  `ota_v<N>/ota_compatibility.in` and refuses the package if the file is
  missing or `compatibility=` is not the built-in `tempotec_v1_x1600_auto`
  ("OTA compatibility file not found" / "OTA compatibility mismatch"). This
  explains the 1.2 failure. Then it runs `local_ota_update.sh` and
  `bootmode.sh Normal`.
- mtd3 (`kernel2`) is byte-identical to mtd1 (`kernel`): both are the 1.3
  `xImage` (md5 `15eb90c0…`) followed by 0xFF. Recovery boots the same kernel
  with a different root.
- mtd2 is exactly our `enable-adb` rootfs (md5 `13b0a5e4…`, 35,778,560 B)
  followed by 0xFF, so the updater writes the image as is.
- The recovery rootfs also has `T90adb` (ADB off) and the same
  `console::respawn:-/bin/sh`, so the serial console gives a root shell there
  too.

- **Volume Up held at power-on starts slot B** (**confirmed on the V1** by the
  owner, 2026-12-25). From the mtd0 dump: the boot loader takes `kernel2` when
  ADC channel 0 reads 1650-1850 mV, whatever `mtd5` says, and the key sits at
  1750. Next held at power-on gives a normal start.
- **With no package on the card, recovery counts down and restarts into the main
  system by itself** (confirmed the same day; `/usr/data` was untouched).

### The player's "Recovery" entry

`hiby_player` contains `/usr/bin/bootmode.sh Recovery`, which writes the fixed
string `ota:kernel2` (any other argument writes `ota:kernel`). This is not a
toggle. It brings back the previous firmware only if that firmware happens to
be in slot B. **Record the slot before each flash** so you know which one holds what.

`/usr/bin/recovery_all.sh` (run by `S39_recovery.recovery` when
`/data/recovery_all` exists) is a **factory data reset** of `/usr/data`, not a
firmware restore.

### Unknown

- **Bootloader fallback: none** (read from the mtd0 dump, 2026-12-25). It
  keeps no count of failed starts, so a slot whose kernel panics will
  boot-loop.
- The MTD partition table comes from u-boot's `mtdparts=` command line, so the
  full map (u-boot, slots, `ota`, `userdata`, others) can only be read on the
  device (`cat /proc/mtd`).
- A button for USB boot is still unknown.

## USB modes: ADB vs storage vs USB DAC

This section is the stock firmware. On our own OS only `adb_demo` exists
(`v1-adb`); USB storage and Rescue ISO add `mass_storage.0` to it
(`v1-usbdisk`), USB DAC adds `uac_sa.a` (`v1-usbdac`), and nothing calls
`uac_device_config.sh`.

There is one device controller (`/sys/class/udc/13500000.otg*`), and only one
configfs gadget can be bound to it at a time.

| Mode | Gadget | Who sets it up |
|---|---|---|
| ADB | `adb_demo`, `18d1:d002`, FunctionFS | `S440adb` (via `T90adb`); `adbd` binds the UDC through `/sbin/usb_adb_enable.sh` |
| USB storage | `android0`, mass storage, LUN = `/dev/mmcblk0` | `hiby_player` (`usb_storage_init.sh`, then writes `UDC` itself) |
| USB DAC | `android0`, `uac_sa` | `hiby_player` → `uac_device_config.sh start` |

Conflicts, read from the scripts:

- `S440adb start` and `uac_device_config.sh start` both exit with an error if
  `/sys/kernel/config/usb_gadget` already exists. Whichever starts first wins.
- With `S90adb` at boot, ADB starts before `hiby_player` (`S92`). The player's
  later write of `13500000.otg_new` to `android0/UDC` should fail with EBUSY,
  so **USB storage and USB DAC are expected not to work while ADB is up**.
- The vendor's own switches, `/usr/bin/adbon` and `/usr/bin/adboff`, treat the
  two as exclusive. `adbon` stops storage and starts ADB, and `adboff` does the
  reverse. Tested 2026-12-01, see "Step 4" below: `adboff` works but is
  unsafe, `adbon` failed.
- **The player's own switch is System settings > "USB device mode"**
  (Storage / Audio / **Dock**; Dock = ADB, the player calls `adbon`/`adboff`
  itself). The V1 hides this menu: `usr/resource/set_functions.json`, the
  player's per-model menu list, has `{"usb_mode":0}`. The visible "USB working
  mode" menu is a different setting (Device / OTG = USB device or host). Patch
  `usb-mode-menu` flips the flag.
- `/usr/data/disableadb` stops `S440adb` from starting. It is on the
  `userdata` partition, so it survives firmware updates.

What this means for the `enable-adb` build: losing USB storage does not cut
off recovery, because the microSD card can always be written from a computer
with a card reader.

## Card over USB with ADB up: `firmware/tools/v1_disk.sh`, 2026-12-01

`firmware/tools/v1_disk.sh on|off|status` installs `firmware/tools/device/v1-usbdisk` to
`/usr/data/bin/` (survives firmware updates) and runs it over ADB. No firmware
change is needed.

- `on`: stops the player, unmounts the card, adds `mass_storage.0`
  (`/dev/mmcblk0`, removable) to the ADB gadget `adb_demo` and rebinds. The
  Mac sees **ADB and the card at once** (one device, two interfaces,
  `File-Stor Gadget`).
- `off`: ejects the disk on the Mac first (refuses to go on if that fails),
  removes the function, rebinds, then **reboots the V1** (the boot mounts the
  card and starts ADB and the player). Takes about 30 s.
- Tested 2026-12-01: 20 MB written from the Mac, md5 checked on the V1 after
  `off` (page cache dropped) matched, ADB stayed up, the V1 did not reboot.
  A first run with an 8 MB image in `/tmp` as the LUN proved the composite
  gadget before the card was used.

Why it works this way:

- The player keeps `.temp/most_played.db` (SQLite) open on the card, so the
  card cannot be unmounted while the player runs. `umount -l` would let the V1
  keep writing while the Mac writes, so it is not used.
- `/usr/bin/hiby_player.sh` runs the player and then **reboots** when it
  exits. `v1-usbdisk` kills exactly the player's parent (only if it is that
  wrapper, and aborts if it survives), then the player. The UI is off while
  the card is exported.
- **A restarted player plays static.** The first version of `off` started
  `hiby_player.sh` again, and the audio was static: the driver
  `sa_hgl_dma` allocates an 8 MiB physically contiguous DMA buffer
  (`page allocation failure: order:11` in `sahd_open`, then `[SAUD]sahd_open:
  malloc hgl memory error`) each time the player opens it. After boot the
  largest free block was 1 MiB, and this kernel has no
  `/proc/sys/vm/compact_memory`. Only a reboot fixes it, so `off` reboots.
  Rule: on this device never restart `hiby_player` without a reboot.
  Confirmed 2026-12-01: after the reboot, playback is clean (no static).
- Unbinding `adb_demo` makes adbd rebind it on its own (FunctionFS sees the
  disconnect), so the script waits for that and binds only as a fallback.
  Unlinking a function from a bound config unbinds the gadget in the kernel.
- When the host ejects a removable LUN, `f_mass_storage` clears
  `lun.0/file` itself.
- Rebinding drops the running `adb shell`, so the device script detaches
  (`setsid`, then `sleep 1` before the shell returns; without the sleep the
  child is killed) and logs to `/tmp/v1-usbdisk.log`.

## Recovery ladder

From cheapest to most invasive:

0. **A new player build does not start** (black screen after `adb reboot`):
   the firmware is fine, only `/usr/data/player/bin/player` is. ADB still
   works; `adb shell cat /tmp/v1-player-launcher.log` says why. Put the kept
   copy back and reboot (player/README.md, "Run on the V1"):
   `adb shell 'cp /usr/data/player/bin/player.bak /usr/data/player/bin/player'`
   then `adb reboot`. No flashing.
1. **SD update to stock.** Pull the microSD, copy the vendor `v1.upt` and
   `v1_md5.txt` to the card root with a card reader, put the card back, and run
   the player's firmware update. The new firmware lands in the other slot. This
   works as long as the player UI starts. Sonix documents the same restore path.
   **On our builds (Rockbox from 2026-12-04, our C player from 2026-12-09)
   there is no HiBy player and so no update menu**: start the update over ADB
   instead, see "Updating without the player" below.
2. **ADB shell** (on the `enable-adb` build). Don't use `adboff` for storage
   (see "Step 4"). Flip slots with
   `flash_erase /dev/mtd5 0 1; printf "%-256s" ota:kernel | nandwrite -s 0 -p /dev/mtd5 -`
   (or `ota:kernel2`). **Check that `mtd5` is named `ota` in `/proc/mtd` first.**
3. **Player "Recovery" entry**: selects slot B (see above). Its location in the
   UI has not been found yet.
4. **Serial console**: `/etc/inittab` respawns `-/bin/sh` on the console, a
   root shell with no login. Use it the same way as ADB. It needs the UART pads
   (`hardware.md`, open question 1) and a kernel that boots. A u-boot prompt on
   the same UART could also change `mtdparts`/boot arguments.
5. **Ingenic boot-ROM USB boot** (`a108:*`, `firmware/tools/probe_v1.py` reports it as
   `bootrom`): the last resort if u-boot itself is broken. It needs a way to force
   boot-ROM mode (unknown on the V1) and a NAND dump to write back. The SD
   updater never writes u-boot, so this should only be needed after a mistake
   made from a shell.

## Flash plan

Before starting:
- A microSD card reader works on the Mac, and the vendor `v1.upt` + `v1_md5.txt`
  (md5 `d3301d39…`) are at hand.
- Battery above 50 %, and the cable is not unplugged during the update.

| Step | Image | Check |
|---|---|---|
| 1 | `work/firmware/v1.3/mod-stock/v1.upt`: unpatched repack, every file byte-identical to stock 1.3 | The update is accepted and the player boots as before. This tests `upt_pack.py`'s container on real hardware with no functional change |
| 2 | `work/firmware/v1.3/mod/v1.upt`: `enable-adb` | `python3 firmware/tools/probe_v1.py` shows `18d1:d002` and `adb devices` lists the V1. USB storage is expected to be missing |
| 3 | On the device, over `adb shell` | Save `cat /proc/mtd`, the `ota` string, `uname -a` and `dmesg` to `docs/`. `nanddump` every MTD partition to the SD card, copy the dumps into `work/dump/`, record their sha256 here |
| 4 | `adboff`, then `adbon` | USB storage comes back, then ADB comes back |
| 5 | (optional) vendor `v1.upt` | Returns to stock, proving rung 1 |

After step 3 a full flash backup exists, which closes the main gap above
(nothing to write back over boot-ROM USB).

### Flash backup, 2026-12-01

Taken with `firmware/tools/dump_mtd.sh` over ADB on the `enable-adb` 1.3 build
(`nanddump --bb=padbad`, each 4 MiB piece checked by MD5 on both sides). Kept in
`work/dump/20261201/` (gitignored, never commit), together with `proc_mtd.txt`
and `SHA256SUMS`. **Copy that folder somewhere outside this machine too.**

| File | Bytes | sha256 | Contents |
|---|---|---|---|
| `mtd0_uboot.bin` | 524,288 | `ab1dd078a1f8ce8f8321ce8010196853580115d0a8a5439cc8a198119eab20e5` | u-boot (SPL header `06 05 04 03`) |
| `mtd1_kernel.bin` | 5,242,880 | `59ceb6a14c10af0555aea79fa6917e3b67aed7a2e7ab5c1480582bf9fb46c349` | 1.3 `xImage` + 0xFF |
| `mtd2_rootfs.bin` | 47,185,920 | `83af64a4729036f33d77ef9cec65644ecfc1dad8a7cc93b35a1f24a4c55ac115` | `enable-adb` rootfs + 0xFF |
| `mtd3_kernel2.bin` | 5,242,880 | `59ceb6a14c10af0555aea79fa6917e3b67aed7a2e7ab5c1480582bf9fb46c349` | same as mtd1 |
| `mtd4_rootfs.bin` | 25,165,824 | `76b1ec4fc426ce18d694be7b31c933b9bfea9ef84a99d8501bc3b20201770e86` | recovery OS squashfs |
| `mtd5_ota.bin` | 524,288 | `554654eab3e87e329d6b3ea96223e484ab065d8e9506eaeeb4435b699eed1617` | `ota:kernel` + padding |
| `mtd6_userdata.bin` | 47,185,920 | `ea89ca049173fbe018bd8ecb8fa99b231a74d95d81b9adbb9762fbdc8e1991a4` | UBI (`UBI#`), settings and player data |

The userdata image was read while UBIFS was mounted, so it may not be
consistent. It is personal data, and restoring it is the last thing to try.

Copy each image to the SD root as **`v1.upt`** (the player mounts
`<sd>/<name>.upt`) together with its `v1_md5.txt`. Remove or rename any
other `.upt` first. `upt_pack.py` builds are not byte-reproducible at the ISO
level (xorriso timestamps), so check the md5 against that build's
`v1_md5.txt`, not against an older note.

**Build from the firmware the device runs.** The unit runs 1.3. All builds
are now made from 1.3 (`work/firmware/v1.3/`, see `firmware.md`):

| Build | md5 |
|---|---|
| `v1.3/mod-stock/v1.upt` (unpatched, all 83 ISO files identical to stock 1.3) | `6176be1e8b70b50bef85be8182f7329c` (2026-12-01) |
| `v1.3/mod/v1.upt` (`enable-adb`) | `00390691bc04d97251b5a8c3d1c153fa` (2026-12-01) |
| `v1.3/mod-usbmode/v1.upt` (`enable-adb` + `usb-mode-menu`), ran 2026-12-01 to 2026-12-04. A copy is on the card as `hiby-usbmode-v1.upt.bak` | `4b389fb01c152646e0b5717368e95769` (2026-12-01) |
| `v1.3/mod-rockbox/v1.upt` (`enable-adb` + `--rockbox`, launcher that mounts the card), ran 2026-12-04 | `7c453f4e6705d27836fb5ffeaba73d1e` (2026-12-04) |
| `v1.3/mod-rockbox-fixes/v1.upt` (`enable-adb` + `fast-boot` + `--rockbox`, patches 0001 to 0004), ran 2026-12-07 to 2026-12-08 | `f0f7a112e480e3217b973d20761728b4` (2026-12-07) |
| `v1.3/mod-rockbox-async/v1.upt` (`enable-adb` + `fast-boot` + `--rockbox`, patches 0001 to 0005), ran 2026-12-08 13:32 to 21:59 | `e78f43454ebd18455d02c9bcb66576c8` (2026-12-08) |
| `v1.3/mod-rockbox-blankfix/v1.upt` (`enable-adb` + `fast-boot` + `--rockbox`, patches 0001 to 0006), ran from 2026-12-08 21:59 | `1efe5afba85500abe6ee276c3cfc8f4b` (2026-12-08) |
| `v1.3/mod-player/v1.upt` (`enable-adb` + `fast-boot`, `firmware/tools/device/v1-player-launcher` as `/usr/bin/hiby_player.sh`: standalone player, card as FAT only), ran 2026-12-09 00:21 to 18:12 | `6c290d536ecdfb61dedb422911f05dc4` (2026-12-09) |
| `v1.3/mod-player-exfat/v1.upt` (same, launcher also mounts exFAT), ran 2026-12-09 18:13 to 2026-12-25 04:18, flashed over ADB from a 256 GB exFAT card. A copy is on the card as `mod-player-exfat-v1.upt.bak`. Rootfs checked against `mod-player`: of 3316 files only `hiby_player.sh` differs; kernel identical | `656524e965ba295ee5c2d79c664fbb6c` (2026-12-09) |
| 0.1.0-alpha.1, made with `firmware/make-image.sh`, **running since 2026-12-26 19:31**, flashed over ADB with `firmware/flash.sh` | `51288d7f0f74bf48ae95c86b404342d6` (2026-12-26) |
| `v1.3/own-os-2/v1.upt` (our own start-up, [own-os.md](own-os.md)), ran 2026-12-25 04:18 to 2026-12-26 19:30, flashed over ADB from the exFAT card | `723eaa4a1061c34dd80c52566ee65421` (2026-12-25) |

**exFAT cards and the recovery OS (2026-12-09, confirmed on the V1 18:12):**
the update from the exFAT card was accepted: about 40 s from reboot to ADB,
flag back to `ota:kernel`, `/usr/bin/hiby_player.sh` has the new md5
(`ff3d6b7e…`), and the launcher mounted the card as exfat on its first try.
Why it works, read from the dump: `recoveryd` mounts the card with `mount -rw /dev/<dev> /tmp/mnt/<dev>`,
no `-t`. Busybox 1.31.1 then tries each type in `/proc/filesystems`. The
recovery kernel (`kernel2`) is byte-identical to `kernel`, which has exfat
built in (`/sys/fs/exfat`, no module). 

## Updating without the player (Rockbox build), 2026-12-04

The Rockbox build has no `hiby_player`, so there is no update menu. The
player's update only set the boot flag and rebooted; `recoveryd` in the
recovery OS then finds `<sd>/v1.upt` on its own (its strings:
`%s/%s.upt`, fallback `update.upt`). So the same update can be started over
ADB. Done twice on 2026-12-04, both accepted and booted:

```bash
# copy under a temporary name, check the md5 from the card, then rename
adb push v1.upt /usr/data/mnt/sd_0/v1.upt.part
adb shell 'cd /usr/data/mnt/sd_0 && sync && echo 3 > /proc/sys/vm/drop_caches && md5sum v1.upt.part'
adb shell 'cd /usr/data/mnt/sd_0 && mv v1.upt.part v1.upt'   # and v1_md5.txt
# set the flag, check it reads ota:kernel2, reboot detached
adb shell '/usr/bin/bootmode.sh Recovery; nanddump -q -l 2048 /dev/mtd5 | head -c 16; echo'
adb shell 'setsid sh -c "sleep 2; sync; reboot" </dev/null >/dev/null 2>&1 & sleep 1'
```

- **Reboot detached.** `(sleep 1; reboot) &` was killed when `adb shell`
  returned: the flag was set but the V1 did not reboot. `setsid` works.
- **ADB drops for a few seconds whenever Rockbox starts**, because Rockbox
  sets up the USB gadget again (serial then reads `0123456789ABCDEF`). A
  command sent then fails with "no devices"; check its output and retry.
- `echo 3 > drop_caches` before `md5sum`, or the check may read the page
  cache instead of the card.
- The whole update (recovery boot, write, reboot) took under a minute for the
  23 MB package.
- **Back to HiBy:** rename `hiby-usbmode-v1.upt.bak` (and its `_md5.txt.bak`)
  to `v1.upt` / `v1_md5.txt` and run the same commands. Not tried yet.
- With no `.upt` or no card, `recoveryd` counts down 11 tries and reboots.
  It sets the flag to `ota:kernel` as soon as it starts, so that reboot goes to
  the main system. It sets `ota:kernel2` just before writing, and it reboots
  after 600 s in any case. Read from its code 2026-12-25, not tried.

## Attempt log

- 2026-12-01: `v1.2/mod-stock/v1.upt` (md5 `18c0e90e…`, verified on the card
  after remount) on a unit running **1.3** → **"Update failed"**; the player
  came back. Packages built from 1.2 lack `ota_v0/ota_compatibility.in`,
  which 1.3 added. The updater scripts are identical in 1.2 and 1.3, so the
  main OS does not block downgrades. Cause confirmed from the dump:
  `recoveryd` refuses packages without `ota_compatibility.in`.
- 2026-12-01: `v1.3/mod-stock/v1.upt` (md5 `6176be1e…`, verified on the card)
  → update accepted, the player booted normally. This build is byte-identical
  to stock 1.3, so it proves only that the device accepts the container,
  not that anything was written. Step 2 shows that.
- 2026-12-01: `v1.3/mod/v1.upt` (`enable-adb`, md5 `00390691…`) → update
  accepted, the player booted, and the device enumerates as `18d1:d002`.
  `adb shell` gives `uid=0(root)`. This proves the SD updater writes our rootfs.
- Copying through the V1's USB storage mode failed three times (see
  `hardware.md`). Use a card reader.

### Step 4: `adboff` / `adbon`, 2026-12-01

- Run from `adb shell` directly, `adboff` killed its own shell partway
  through: `S440adb stop` ran, storage never started, and the V1 dropped off
  USB until a reboot. Detach it (`setsid sh -c "sleep 2; adboff"`) so the
  shell can return first.
- Detached, `adboff` works: the Mac sees the **whole card** (`/dev/mmcblk0`)
  as `File-Stor Gadget` (124.8 GB). **Unsafe**: the player still has
  `mmcblk0p1` mounted rw at `/usr/data/mnt/sd_0`, so the card is mounted on
  two hosts at once. The player's own Storage mode (`V1 U-DISK`) unmounts
  first and exports `mmcblk0p1`.
- `adbon` 30 s later did not bring ADB back. From its trace
  (`work/logs/20261201_adboff_adbon.log`): `usb_dev_mass_storage.sh stop
  /dev/mmcblk0` did not find the function it had created (`mass_storage.2`,
  file `/dev/mmcblk0`), fell back to deleting `mass_storage.0` (the
  player's), deleted `.1`, saw `.2` still there and **rebound the UDC to
  storage**. Then `S440adb start` exited with "usb configfs already mounted".
  So `adbon` only works when `adboff` was the last thing to touch configfs.
- After that, every boot came up in the player's Storage mode
  (`22e1:0101`, now with strings `TempoTec`/`V1`/`TempoTec V1`), with or
  without the cable at boot, so it is not a boot race. Something persistent
  in `/usr/data` changed; most likely the player's saved USB mode, which it
  reapplies at boot by calling `adboff`. Not confirmed, because there was no
  shell left to look.
- Way back without a shell: flash `v1.3/mod-usbmode/v1.upt` (`enable-adb`
  `usb-mode-menu`). **Done 2026-12-01**: the update was accepted, System
  settings shows "USB device mode", and ADB is back after boot
  (`set_functions.json` on the device reads `{"usb_mode":1}`).

### The "USB device mode" menu with `enable-adb`, 2026-12-01

- The menu lists only **Storage** and **Audio**. Dock is not offered (the
  player probably adds it only after a "smart accessory" check, see
  `set_sa_verification` in `dmesg`). `set_functions.json` decides whether the
  menu appears, not its items.
- The player applies the mode when a cable is connected while it runs, not at
  boot. At boot `S90adb` binds the UDC first, so **every boot gives ADB**,
  whatever the menu says.
- **Storage**: on replug the player unmounts the card, points
  `android0/functions/mass_storage.0` at `/dev/mmcblk0` and tries to bind
  the UDC. `adb_demo` holds it, so the bind fails silently: **the card is
  neither mounted on the V1 nor exported**, and ADB stays up. Leaving Storage
  remounts the card. Don't use Storage on this build.
- **Audio**: on replug the card stays mounted, ADB stays up, and the player
  removes `android0`. **Use Audio as the normal setting** on the `enable-adb`
  build (USB DAC itself does not work while ADB holds the UDC).
- Copy files with `firmware/tools/v1_disk.sh` (next section) or a card reader.
- `dmesg` shows `FAT-fs (mmcblk0p1): Volume was not properly unmounted` on
  each remount: the dirty bit left by restarts with the card mounted. A
  read-only `fsck_msdos -n` from the Mac found no errors.

## Leads

- Sonix runs ADB together with its own USB sharing ("Live USB" over WebUSB). Its
  gadget setup shows one way to combine ADB and storage in a single composite
  gadget (`storage,adb` also appears in `hiby_player`).
