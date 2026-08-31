# Rockbox for the V1

> **Archived 2026-12-10.** Superseded by the C player (`player/`). Moved
> here from `rockbox/`. Paths in older notes map as: `rockbox/` →
> `archive/rockbox/`, `tests/test_{power_hold,touch_mta,backlight_async}*` →
> `archive/rockbox/tests/`, `tools/v1_rockbox.sh` → `archive/rockbox/`,
> `docs/rockbox.md` and `docs/superpowers/` → `archive/rockbox/docs/`,
> other `tools/` and `tests/` → `firmware/`.

Our changes to Rockbox, kept as patches over a pinned upstream commit. The
source itself lives in `work/rockbox` (gitignored). Everything under this
directory that patches Rockbox is GPLv2 or later, like Rockbox.

Design: `docs/specs/2026-12-02-rockbox-v1-design.md`.
Plan: `docs/plans/2026-12-02-rockbox-v1.md`.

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

`tools/v1_rockbox.sh` installs Mono by default (`theme/v1-mono.cfg` on top
of `theme/v1-lite.cfg`, since 2026-12-08). `THEME=nightpod` installs
Nightpod instead (`theme/v1-nightpod.cfg`). Nightpod rev. 4 is by Christian
Soffke, CC-BY-SA. Its files stay in `work/themes/nightpod4`, not in git, and
the script edits the skins as it copies them. `THEME=lite` keeps Rockbox's
built-in look.

`tools/v1_rockbox.sh theme` writes only the files that changed (the card is
failing). It stops the launcher first: on a flashed V1 the launcher
reboots when Rockbox exits, which would land in the middle of the copy.

Mono went on the card at 00:19 on 2026-12-08 (`THEME=mono ... theme`: three
files written, `config.cfg` and the two skins, md5 checked). Before that
the card's config named `wps/terminal.wps` and `wps/terminal.sbs`, a theme
that is not from this repo; both files are still on the card. Its `.sbs` does not parse (`checkwps`: line 5, "Not enough
arguments", at `%Vi(0,32,240,-,1)`, which has no label), so Rockbox fell
back to its built-in status bar and drew it over that theme's own strip.

Owner's verdict on Rockbox after using it, 2026-12-02: "surely better". That
is an opinion. CPU and RAM during playback are not yet measured against HiBy.
Idle CPU was 4.4 % for Rockbox against 4.3 % and 1.9 % for HiBy, so it is not
settled which is lighter.

**Flashed on 2026-12-04** (`docs/rockbox.md`, "Flashed"): the V1 boots
straight into Rockbox, and the launcher mounts the card itself.

### Lite (`theme/v1-lite.cfg`)

No skins, backdrop or album art, so little is loaded or drawn. Plain lists in
18-Fixed with small Tango icons and a flat colour selection bar.

### Mono (`theme/v1-mono.wps`, `.sbs`, `.cfg`)

Overhaul on 2026-12-08 (not yet seen on the V1): amber accent, a large
elapsed time in 35-Adobe-Helvetica-Bold (built by `build.sh`), centred title
and artist. `checkwps` passes both skins. The description below is the
previous version.

Written for this repo on 2026-12-08. Text on black, one accent colour (the
list selection bar), with no album art and no bitmaps, so a track change decodes nothing extra.

- Now Playing (redone 2026-12-08 after feedback that it looked generic):
  clock and battery at the top, "paused" between them only while paused;
  title and artist; a thin bar with elapsed time and length. One font
  (18-Fixed, it covers CJK and Vietnamese), one text colour, no labels.
  Seen on the V1 the same day, playing and paused, with the file
  bind-mounted from `/tmp`. On the card since 13:33 the same day.
- Other screens: a 22-pixel strip with the screen title on the left and the
  clock and battery on the right; lists start under it, with a thin
  scrollbar and a muted blue selection bar.
- Fonts: 18-Fixed (built by `build.sh`); the `.sbs` also uses
  12-Adobe-Helvetica-Bold (in `rockbox.zip`).

Checked on the V1 on 2026-12-08, with the files bind-mounted over the
card's so nothing was written to it: Now Playing, the main menu, the file
browser (Korean and Vietnamese names) and Settings drew as intended, and
taps landed on the list items under the strip. Not checked: the USB screen,
the quick screen, pop-up menus and plugins.

Two things to know when editing the `.sbs`:

- The list area must be `%Vi(-,...)`. Rockbox looks the UI viewport up by
  the default label `-` (`apps/gui/statusbar-skinned.c`,
  `sb_skin_get_info_vp`) unless the skin enables a named one with
  `%VI(name)`. With a named `%Vi` and no `%VI`, lists used the whole
  screen and drew over the strip.
- Check a skin before copying it with `checkwps`, built in the colima VM:
  `../tools/configure --target=tempotecv1 --type=c` in a fresh build
  directory, then `make`. `configure` asks for `sdl2-config`; a stub script
  that prints nothing is enough, because `checkwps` does not use SDL. Run it
  on files under `$HOME`: the VM does not see `/private/tmp`.
