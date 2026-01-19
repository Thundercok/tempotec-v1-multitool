# Rockbox for the V1

Our changes to Rockbox, kept as patches over a pinned upstream commit. The
source itself lives in `work/rockbox` (gitignored). Everything under this
directory that patches Rockbox is GPLv2 or later, like Rockbox.

Design: `docs/superpowers/specs/2026-12-02-rockbox-v1-design.md`.
Plan: `docs/superpowers/plans/2026-12-02-rockbox-v1.md`.

| | |
|---|---|
| Upstream | https://github.com/Rockbox/rockbox (read-only mirror of git.rockbox.org) |
| Pinned commit | `bd3aa6088d37de29b13a7e9ef85e52a6a222fba3` (2026-12-01) |
| Toolchain | `mipsel-rockbox-linux-gnu`, gcc 9.5.0, glibc 2.27, alsa-lib 1.0.26, in the colima VM at `/opt/rockbox` |

```bash
rockbox/apply.sh                     # clone if needed, reset to the pin, apply patches/
rockbox/toolchain.sh                 # build the toolchain in the colima VM (30-60 min, once)
rockbox/build.sh                     # -> work/rockbox/build-v1/rockbox.v1 and rockbox.zip
rockbox/check_glibc.sh work/rockbox/build-v1/rockbox.v1   # fail if it needs glibc > 2.22
```

To change Rockbox: commit in `work/rockbox` (branch `tempotecv1`), then
`git format-patch <pin>..HEAD -o ../../rockbox/patches` and commit the patches
here. `apply.sh` refuses to run over uncommitted changes in `work/rockbox`.

## The `tempotecv1` target (`patches/0001-tempotecv1-hosted-target.patch`)

A hosted HiBy OS target cloned from the HiBy R1 (`hibyr1`), `configure`
menu number 305, target id / model number 134.

The V1 reuses the R1's target tree (`firmware/target/hosted/hiby/r1/`):
its key codes and input driver names ("jz adc keyboard", "md-gpio-keys"),
battery driver and ALSA codec controls are the same (see `docs/rockbox.md`).
The plan had a separate `v1/` tree; it would have been a copy, so it was
dropped. What differs is in `config/tempotecv1.h` and `configure`:

| | R1 | V1 |
|---|---|---|
| Screen | 480x800, 233 dpi | 240x320, 200 dpi (diagonal not measured, 2.0" assumed) |
| Mount points | `/data/mnt/sd_0`, `/data/mnt/usb` | `/usr/data/mnt/sd_0`, `/usr/data/mnt/usb` |
| `memory=` (audio buffer is `memory - 1` MiB) | 16 | 6 |
| LED | `led-r1.c` | none (the V1's `leds_sgm31324` is not wired up) |
| USB vendor id | 32BB | 22E1 |
| Built-in fonts | 20/24 px Terminus | 14 px Terminus (UI), 12 px (bootloader) |
| Output | `rockbox.r1` | `rockbox.v1` |

Unchecked on the V1 so far: the power-supply names Rockbox reads
(`/sys/class/power_supply/battery` and `usb`, from `hibylinux.h`) and the
backlight path. Read them over ADB before the first run.

## Theme (`theme/v1-lite.cfg`)

No skins, backdrop, icon files, album art or loadable font: every `-`
makes Rockbox use what is compiled in, which is the least RAM and the least
drawing per frame. Text-only lists with a flat colour selection bar.
