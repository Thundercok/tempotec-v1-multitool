# Security analysis: TempoTec V1 firmware

Scope: the V1's **own** firmware and update/boot path, on our own unit, for
modding and recovery. Everything here is already derived and most of it is
checked on the device; this file gathers it and names, per finding, where it
comes from and how to test it. Nothing here targets a host the V1 is plugged
into — see [Out of scope](#out-of-scope).

Sources: [firmware.md](firmware.md) (the `.upt` container, kernel, rootfs,
on-device updater), [hardware.md](hardware.md) (SoC, memory map, console),
[recovery.md](recovery.md) (boot/update flow, slots, flashing).
Firmware analysed: **1.3** (the build on this unit). Binary dumps are in
`work/` (gitignored); only hashes and findings are committed.

## Summary

| # | Finding | Status | Impact |
|---|---|---|---|
| 1 | Update images carry **no signature**; integrity is MD5 only | **confirmed on device** | Arbitrary kernel/rootfs can be flashed by recomputing MD5s |
| 2 | **No anti-rollback**: main-OS version check commented out | **confirmed** (scripts) | Downgrade to any compatible build accepted |
| 3 | **Root shell, no login** on serial console and ADB | **confirmed on device** | Full root with physical (UART) or USB (ADB build) access |
| 4 | Kernel/rootfs likely **not verified by u-boot** | unknown (u-boot not dumped-analysed) | If true, a modified image boots unchallenged |
| 5 | Control flags on `userdata` **survive updates** | **confirmed** (partition + scripts) | Persistence across reflash (`disableadb`, saved USB mode) |
| 6 | **No boot fallback / attempt counter** found | unknown (u-boot) | A bad kernel in a slot likely boot-loops (brick risk) |
| 7 | Ingenic boot-ROM USB recovery exists | unconfirmed (trigger unknown) | Last-resort unbrick; also a write path with physical access |

The device is **embedded Linux** (Ingenic X1600, Linux 4.4.94 MIPS32r2 o32,
glibc 2.22), not a bare-metal RTOS, so the "memory map" is the NAND/MTD layout
plus u-boot's `mtdparts`, not a flat load map.

## Memory map (NAND)

Confirmed from `/proc/mtd` and a full NAND dump, 2026-12-01 (see
[hardware.md](hardware.md)). NAND, `flashtype=nand`, 125 MiB total, 128 KiB
erase blocks.

| mtd | Name | Size | Role | In `.upt`? |
|---|---|---|---|---|
| 0 | `uboot` | 512 KiB | bootloader (SPL header `06 05 04 03`) | **no** |
| 1 | `kernel` | 5 MiB | main kernel (`xImage`, u-boot legacy uImage, self-decompressing MIPS) | yes (slot A) |
| 2 | `rootfs` | 45 MiB | main rootfs, SquashFS 4.0 lzo, ro (`root=/dev/mtdblock_bbt_ro2`) | yes (slot A) |
| 3 | `kernel2` | 5 MiB | recovery kernel (byte-identical to mtd1) | — |
| 4 | `rootfs` | 24 MiB | **recovery OS** squashfs (`recoveryd`), *not* a symmetric B slot | — |
| 5 | `ota` | 512 KiB | boot selector: 256-byte space-padded `ota:kernel` / `ota:kernel2` | **no** |
| 6 | `userdata` | 45 MiB | UBIFS `/usr/data` | **no** |

RAM: `mem=64M@0x0`, ~57 MB to Linux. The tight resource is **contiguous**
memory: the audio driver needs an order-11 (8 MiB) DMA buffer that is only
available right after boot, so `hiby_player` must never be restarted without a
reboot (see [recovery.md](recovery.md)).

Unknown at the binary level (u-boot not disassembled; dumps not in git):
kernel load/entry address, and whether u-boot verifies anything. Recipe in
[Unknowns](#unknowns).

## Boot and update chain

Read from the rootfs scripts and confirmed against the NAND dump
([recovery.md](recovery.md)):

1. u-boot reads the MTD table from its own `mtdparts=` command line and the
   active-slot string from **mtd5** (`ota:kernel` → A, `ota:kernel2` → B).
2. It loads the chosen kernel (mtd1/mtd3) and boots with the matching root
   (mtd2 main, mtd4 recovery).
3. **SD / ADB update:** `hiby_player` (or `recoveryd` directly) finds
   `<sd>/v1.upt`, writes `ota:kernel2`, reboots into the **recovery OS**
   (mtd4). `recoveryd` validates the package, then `flash_erase` + `nandwrite`
   into the **main** slot (mtd1/mtd2) and sets `bootmode.sh Normal`
   (`ota:kernel`).
4. The slot pointer is written **last**, only after every image passes its MD5
   check, so a failed or power-cut update leaves the pointer on the intact
   slot. u-boot and `userdata` are never part of a `.upt`, so an update cannot
   overwrite the bootloader.

`.upt` container (confirmed, [firmware.md](firmware.md)): ISO 9660 (volume
`CDROM`) holding `kernel` (`xImage`) and `rootfs.squashfs`, each split into
512 KiB chunks with an MD5 hash chain. `recoveryd` additionally requires
`ota_v0/ota_compatibility.in` to read `compatibility=tempotec_v1_x1600_auto`
(a packaging guard, not a signature) and refuses the package otherwise — this
is why a 1.2 package fails on a 1.3 unit.

## Findings

### 1. Unsigned update, MD5-only integrity — confirmed on device

Evidence: `firmware/tools/upt_unpack.py` / `upt_pack.py` and
[firmware.md](firmware.md). The package has no signature anywhere; integrity
is the per-chunk MD5 chain plus a whole-image MD5 in `ota_update.in`.
`upt_pack.py` rebuilds the stock 1.2/1.3 rootfs **byte-identical** and repacks
a modified rootfs by simply recomputing the MD5s. A modified image is accepted
as long as the MD5s are consistent and `ota_compatibility.in` is present.

Test (already done, 2026-12-01): `mod-stock` (every ISO file byte-identical to
stock) booted unchanged → container accepted; then `enable-adb`
(`T90adb`→`S90adb`) → device enumerates `18d1:d002` and `adb shell` returns
`uid=0(root)`. That proves the SD updater writes an attacker-chosen rootfs.

### 2. No anti-rollback — confirmed (scripts)

Evidence: `/etc/ota_bin/` version check is commented out (`# exit 2`), and
`recoveryd` only gates on the compatibility string, not on version
([recovery.md](recovery.md), attempt log). Any build carrying
`ota_compatibility.in` is accepted regardless of version number.

Test on device: pack an older firmware (keep `ota_compatibility.in`), flash,
confirm it boots. Relevant for rolling back to a build with a known weakness.

### 3. Root shell with no authentication — confirmed on device

Evidence: `/etc/inittab` has `console::respawn:-/bin/sh`, i.e. a root shell
with **no login** on the serial console; the recovery rootfs is the same
([firmware.md](firmware.md), [recovery.md](recovery.md)). Console is
**`ttyS2` @ 3,000,000 baud 8N1** (`/proc/cmdline`). The `enable-adb` build also
gives an `adbd` root shell over USB.

Test — the hardware steps are yours to run:
- **UART:** open the case, find the `ttyS2` pads, wire a 3 Mbaud-capable
  USB-UART adapter (FT232H / CP2102N) at 3000000 8N1. You get a root shell with
  no login, and this is also where a u-boot prompt would appear at boot (see
  finding 4). UART pad location is still open ([hardware.md](hardware.md) Q1).
- **ADB:** flash `v1.3/mod/v1.upt` (`enable-adb`), then
  `python3 firmware/tools/probe_v1.py` and `adb shell id`.

### 4. No verified boot on kernel/rootfs — unknown (u-boot not analysed)

Nothing in the rootfs verifies kernel or rootfs signatures (there are none —
finding 1). Whether **u-boot** itself verifies the image it loads is unknown:
`mtd0_uboot.bin` has not been disassembled, and the dump is not in git.

Test on device / from the dump:
- Parse the uImage header in the `kernel` dump for load/entry addresses
  (`dumpimage -l mtd1_kernel.bin`, or read the 64-byte header: load addr at
  offset 16, entry at offset 20).
- Disassemble `mtd0_uboot.bin` (MIPS, XBurst) and grep strings for a verify
  step, or stop at the u-boot prompt over UART and inspect `printenv` /
  `bootcmd`. If `bootcmd` is a plain `nand read` + `bootm` with no hash/sig
  check, finding 4 is confirmed.

### 5. Persistence across updates via `userdata` — confirmed

Evidence: control flags live on **mtd6** (`userdata`, UBIFS), which no `.upt`
touches. `/usr/data/disableadb` stops `S440adb`; the player's saved USB mode is
reapplied at boot ([recovery.md](recovery.md)). So state placed under
`/usr/data` survives a firmware reflash — useful for a persistent mod, and the
reason a stuck USB mode had to be fixed by flashing a different build rather
than reflashing the same one.

Test on device: drop a marker under `/usr/data`, flash a different build,
confirm the marker is still there.

### 6. No boot fallback / attempt counter — unknown (u-boot)

Nothing in the rootfs records a successful boot or counts attempts, and u-boot
is not in the `.upt`. Working assumption: **no** automatic fallback, so a slot
whose kernel panics boot-loops. This is a brick risk, not an attacker gain, but
it bounds how safe slot flips are.

Test: watch the UART at boot for `bootcount` / `altbootcmd` behaviour, and
`strings mtd0_uboot.bin | grep -iE 'bootcount|altboot|bootlimit'`.

### 7. Ingenic boot-ROM USB recovery — unconfirmed

Ingenic SoCs expose a boot-ROM USB mode (vendor VID `a108`);
`firmware/tools/probe_v1.py` already classifies it as `bootrom`. It is the
last-resort unbrick path (and, with physical access, a NAND write path). The
button/pin combo to force it on the V1 is unknown, and it needs a NAND image to
write back — `firmware/tools/dump_mtd.sh` has already produced a full 7-partition
backup (`work/dump/20261201/`), so the write-back material exists.

Test: look for a boot-select pad/button, watch for a new `a108:*` USB ID.
Only needed after a u-boot-level mistake, since the SD updater never writes
mtd0.

## Out of scope

The V1's kernel has USB **host** mode (`dwc2`, `usb-storage`, `snd-usb-audio`,
`usbhid`/`hidraw`) and a configfs/FunctionFS gadget stack. Turning the V1 into a
BadUSB / HID injector against **whatever machine it is plugged into** is an
attack on other people's systems, not on the V1, and stays out of this work.
This file covers only the V1's own firmware, update and boot path.

**2026-12-15, owner decision:** the BadUSB page (`player/tools/device/v1-badusb`,
`src/ducky.c`, `src/hidkbd.c`) is built, but scoped to the owner's own
machines only — named so this stays an exception, not a reopening of the
general exclusion above: the owner's MacBook Pro M1 and Intel NUC. It ships no
payload (`tools/ducky-examples` stays harmless, as its README says); any
script beyond that is the owner's own, run only against those two machines.
Anyone extending this to an unnamed or third-party machine needs their own
explicit authorization, recorded here the same way, first.

## Unknowns

| Unknown | How to resolve |
|---|---|
| u-boot verifies the kernel? (finding 4) | disasm `mtd0_uboot.bin`; or `printenv`/`bootcmd` at the u-boot UART prompt |
| Kernel load/entry address | `dumpimage -l` on the `kernel` dump, or parse the uImage header (load @0x10, entry @0x14) |
| Boot fallback / attempt counter (finding 6) | UART at boot; `strings mtd0_uboot.bin | grep -iE 'bootcount|altboot'` |
| `recoveryd` full validation logic | `unsquashfs` the mtd4 dump; read `recoveryd` + `etc/ota_bin/` |
| Boot-ROM trigger (finding 7) | find the boot-select pad/button; watch for USB VID `a108` |
| UART pad location | open the case; probe for `ttyS2` (3 Mbaud) ([hardware.md](hardware.md) Q1) |
