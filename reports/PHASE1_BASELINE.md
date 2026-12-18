# Phase 1 Baseline: TempoTec V1 (2026-12-18)

Read-only. No source, firmware or device config changed. Raw output: `reports/evidence/*.txt`.

## Verified (from device)
| Item | Value |
|:---|:---|
| ADB | 1 device, authorized (`ingenic_2233`) |
| SoC / machine | Ingenic XBurst X1600 (`x1600_halley6_module_base`), mips32r2 + FPU |
| Kernel | Linux 4.4.94+ #120 (built 2026-10-13), PREEMPT, mips |
| Cmdline | `mem=64M`, NAND, rootfs squashfs read-only (`mtdblock_bbt_ro2`) |
| RAM | MemTotal 56936 kB; MemFree 1504 kB at capture (MemAvailable 34948 kB) |
| Root fs | squashfs, 100% full, read-only |
| `/usr/data` | ubifs rw,sync, 35.8M, 69% used (10.4M free) |
| SD card | `/dev/mmcblk0p1` exFAT 233G, mounted at `/usr/data/mnt/sd_0` |
| NAND | 7 MTD parts: uboot, kernel, rootfs, kernel2, rootfs, ota, userdata |
| Net | `wlan0` up (module `cywdhd`), `hci0` present but DOWN |
| Power | `ac` and `axp_battery` (AXP PMIC); battery Full, health Good at capture |
| Modules | sound card, ST7789 LCD, CST8xx touch, ADC keys, SGM31324 LEDs, earpods ADC, efuse |
| Player | `/usr/data/player/bin/player`, PID 1222, started by `hiby_player.sh` |
| Player ELF | MIPS32r2 LE, o32, hard-float, GCC 9.5.0, GLIBC symbols up to 2.17 |

## Repo vs device binary
| Build | Size | md5 |
|:---|---:|:---|
| Device | 4069196 | `8e0fef9c43f7415f24c51a25cca5a85f` |
| HEAD `8349b00` | 4073504 | `013f7ce8e4b0b7fec948988399d9e5a6` |
| `0b3ec8a` | 4059844 | `561b540638ace67d7371e154c0e36cc5` |
| `68842a1` | 4049168 | `48db870ed944093551c9247829995683` |

- **Verdict:** the device binary matches **no** committed state.
- **Size:** it sits between `0b3ec8a` and HEAD.
- **Strings:** HEAD has `v1_sys_supply_lines`; the device does not.
- **Likely cause:** it was built from an uncommitted working tree (sysinfo work in progress).
- **Not proven:** a rebuild of the same source may still differ (toolchain flags, paths).
- **Toolchain:** the Docker `v1-toolchain` image, GCC 9.5.0, matches the device `.comment`.
- **Warning:** HEAD builds with a `-Wformat-truncation` warning at `src/ui.c:12003` (`eq_name`, 64 bytes).

## Unknowns
1. Exact source state of the device binary.
2. Volume defaults on the device (saved settings may override the new -12 dB / -24 dB).
3. Flicker (HANDOFF item 5): needs a visual check.
4. Long-session stability: not tested.
5. Whether the System Info POWER tab and storage browser behave on device (the device build lacks them).

## Next action
Install HEAD's `player.v1` on the device, back up `player.device` first, then check volume, flicker and System Info by eye.
