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

`rockboxdev.sh --target=y` ends with libraries "needed only for bluetooth
support" (libffi, zlib, glib, expat, dbus). glib 2.46.2 fails to configure on
Ubuntu 24.04 (no `gtkdocize`); Rockbox's HiBy code does not use any of them, so
the toolchain is usable once gcc, glibc and alsa-lib are installed (2026-12-02).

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
| LED | `led-r1.c` | `tempotecv1/led-tempotecv1.c` (SGM31324): green playing, orange paused, red blink charging, off otherwise. The owner reports the LED works (2026-12-02) |
| USB vendor id | 32BB | 22E1 |
| Built-in fonts | 20/24 px Terminus | 14 px Terminus (UI), 12 px (bootloader) |
| Output | `rockbox.r1` | `rockbox.v1` |

Checked on the V1 over ADB (2026-12-02):

| Rockbox reads | On the V1 |
|---|---|
| `/sys/class/power_supply/battery/{status,voltage_now,capacity,time_to_empty_now}` | present (4.37 V, 100 %); no `current_now`, and the config does not ask for it. `axp_battery` also exists but reads 0 V |
| `/sys/class/power_supply/usb/online` | present |
| `/sys/class/backlight/backlight_pwm0/brightness` | present, but `max_brightness` is 101, so the config sets the range to 1-100 (default 30) |
| `/dev/input/event0..3` | `md-gpio-keys`, `hyn_ts` (touch), `jz adc keyboard`, `earpods_adc` (headset remote) |
| `/sys/class/switch/{headset,balance}/state` | only `headset`; the code skips a missing file |
| `/data` | a symlink to `/usr/data` (32.5 MB free) |

## Themes

`tools/v1_rockbox.sh` installs Nightpod by default (`theme/v1-nightpod.cfg`
on top of `theme/v1-lite.cfg`). Nightpod rev. 4 is by Christian Soffke,
CC-BY-SA. Its files stay in `work/themes/nightpod4`, not in git, and the
script edits the skins as it copies them. `THEME=lite` is text only.

Owner's verdict on Rockbox after using it, 2026-12-02: "surely better". That
is an opinion. CPU and RAM during playback are not yet measured against HiBy,
and idle CPU is still higher (4.4 % against 1.9 %).

### Lite (`theme/v1-lite.cfg`)

No skins, backdrop or album art, so little is loaded or drawn. Plain lists in
18-Fixed with small Tango icons and a flat colour selection bar.
