# What Rockbox already knows about HiBy OS players

Read on 2026-12-02 from the GitHub mirror `Rockbox/rockbox` (master, last
push 2026-12-01) with `gh api`, without cloning. We are writing our own player
and tool shell (C + LVGL, see roadmap Phase 4). This file records what
Rockbox's HiBy ports tell us about the V1, and what we can reuse.

## The HiBy R1 is close to a V1

| | HiBy R1 (Rockbox) | V1 (ours) | Source |
|---|---|---|---|
| SoC | Ingenic X1600E | X1600 (E unconfirmed) | `firmware/export/config/hibyr1native.h` |
| RAM | 64 MiB LPDDR2 | 64 MB | same |
| SD mount | `/data/mnt/sd_0` (`PIVOT_ROOT`) | `/usr/data/mnt/sd_0` | `config/hibyr1.h` |
| Firmware file | `.upt` with `ota_v0/xImage.*` and `rootfs.squashfs.*` | same layout | `tools/r1_patcher/r1_patcher.sh` |
| Screen | 480×800, RGB565 | 240×320, RGB565 | `config/hibyr1.h`, `/sys/class/graphics/fb0` |
| Buttons | keymap `HIBY_R3PROII_PAD`, plus touch | 6 keys, plus touch | `target/hosted/hiby/r1/button-r1.c` |

The R1 has two ports. One is *hosted*: Rockbox runs as a Linux program in
place of `hiby_player`. The other is *native* (bare metal, no Linux),
completed on 2026-09-09. Both are active in 2026. The hosted HiBy code is
shared by the R1, R3 Pro II and HiDiz AP80 Max (`target/hosted/hiby/`).

## Confirmed on the V1

**ALSA mixer controls match.** `amixer controls` on the V1 lists exactly the
controls that `target/hosted/hiby/hibylinux_codec.c` drives:

```
Left Playback Volume   Right Playback Volume   Mute Output   Soft Mute
Digital Filter         Output Port Switch      DOP_EN        NOS_EN   DRE_EN
```

So the V1's sound driver stack (`sa_sound_hbc3000`, `codec_cs43198_dual`)
offers the same mixer controls as the R1 family. We can drive volume,
mute and output routing the way Rockbox does.

## How Rockbox does it (to copy the approach, not the code)

- **Start-up.** `tools/hiby_patcher.pl` and `r1_patcher.sh` unpack the stock
  `.upt`, replace `/usr/bin/hiby_player.sh` with a launcher, and repack. The
  launcher kills `hiby_player` and runs the Rockbox binary, then reboots when
  it exits. This is what `tools/upt_pack.py` already does with patches, and it
  keeps `S50sys_server`, Wi-Fi and Bluetooth.
- **Audio.** `target/hosted/pcm-alsa.c` opens the PCM **once** at init. On a
  sample-rate change it calls `snd_pcm_drop` and sets the hardware parameters
  again, without closing the device. On the V1 that matters because
  `sa_hgl_dma` needs an 8 MiB contiguous buffer (docs/recovery.md). Still
  unconfirmed: whether that buffer is allocated at `open` or at `hw_params`.
  Test it with our own program before relying on rate changes.
- **Buttons.** `target/hosted/button-devinput.c` reads `/dev/input/event*`
  (evdev). The V1's keys arrive there as standard codes (docs/hardware.md).
- **Screen.** `target/hosted/lcd-linuxfb.c` draws straight into `/dev/fb0`
  with mmap.
- **USB.** `target/hosted/hiby/usb-hiby-gadget.c` drives the configfs gadget.
  Its commit "hibyr1: fix USB gadget UDC unbind (empty write is a no-op)"
  (2026-07-02) is the same behaviour we worked around in `v1-usbdisk`.

## Toolchain

Rockbox builds its own `mipsel-rockbox-linux-gnu` toolchain
(`tools/rockboxdev.sh`): binutils 2.38, gcc 9.5.0, Linux headers 3.10.108,
glibc 2.27 (`--enable-oldest-abi=2.16`), alsa-lib 1.0.26. The V1 has glibc
2.22, so a binary linked against 2.27 may need symbol versions the V1 lacks
(unconfirmed). For our own code we target glibc 2.22 directly with Zig.

## License

Rockbox is GPLv2 or later. Reading it to learn how the hardware behaves, and
using the same ALSA control names, is fine. Copying its code (for example
`pcm-alsa.c` or `alsa-controls.c`) makes our app GPLv2+. This repo has no
license yet, so decide before copying any code.

## HiBy baseline for the gate, 2026-12-02

Measured over ADB with `tools/v1_rockbox.sh measure` on firmware 1.3 with
`enable-adb`, `hiby_player` (comm `system_main_thr`) running since boot.
CPU is busybox `top`'s %CPU for the player, sampled once a second.

| State | RSS (peak) | Threads | CPU mean / max | MemAvailable |
|---|---|---|---|---|
| Idle in a menu, nothing playing (10 s) | 14.8 MB (16.3 MB) | 31 | 4.3 % / 6 % | 22.4 MB |
| Idle again, nothing playing (30 s, re-measured) | 12.7 MB (16.3 MB) | 31 | 1.9 % / 3 % | 22.3 MB |
| Playing a FLAC, no input (30 s) | 14.1 MB | 31 | 4.7 % / 7 % | 22.4 MB |
| Playing, scrolling a long list with Next (30 s) | 13.5 MB | 31 | 9.0 % / 80 % | 22.4 MB |

The first 10 s idle sample (4.3 %) likely caught leftover work; the 30 s
re-measure gives 1.9 %, so playing a FLAC adds roughly 3 points. Scrolling spikes to 80 % of a core. The V1's
kernel has no `/proc/asound`, so playback could not be confirmed from ALSA.
Rockbox passes the gate if it is below these with the same FLAC and the
same kind of scrolling, and all six keys work.

## Flashed, 2026-12-04

The owner chose to flash before the gate was measured. Build
`v1.3/mod-rockbox/v1.upt` (md5 `7c453f4e…`, how to update: `recovery.md`).
Rockbox is `/usr/bin/rockbox`, and `tools/device/v1-launcher` is
`/usr/bin/hiby_player.sh`. HiBy is removed from the rootfs.

**Why the ADB trial went back to HiBy (2026-12-02 to 12-03).** Nothing
started Rockbox at boot. `tools/v1_rockbox.sh run` lasts until the next
power-off, so the trial fell back to HiBy whenever the V1 was turned off.

**The card is mounted by `hiby_player`, not by `sys_server`.** The first
flashed boot ran Rockbox with no card. There was no `FAT-fs` line in
`dmesg`, `sd_0` was not in `mount`, and the launcher had waited 20 s for
`.rockbox` for nothing. `hiby_player` asks `sys_server` to mount the card
(`MOUNT:MOUNT:%s %s` in `sys_server`), and `sys_server` does not mount it by
itself. Rockbox's `disk_mount_all()` (`usb-hiby.c`) runs only after USB
storage ends. The launcher now mounts `/dev/mmcblk0p1` itself as vfat, with
the options HiBy's mount had:
`rw,relatime,fmask=0022,dmask=0022,codepage=936,iocharset=utf8,shortname=mixed,errors=remount-ro`.
It falls back to `/dev/mmcblk0`, and still starts Rockbox if the mount fails.
`tests/test_launcher.sh` covers this (9 tests). Confirmed on the next boot:
mounted at 4 s, then Rockbox showed the Nightpod file list.

Seen on the V1 after flashing:

| | Result |
|---|---|
| Boot to Rockbox | yes. The file list from the card had appeared by about 30 s after power-on (second boot) |
| CPU right after start | 77 % at 30 s, then 0, 5, 0, 9, 0 % (`top`, five samples 3 s apart) |
| ADB | up. Rockbox's gadget drops it for a few seconds as it starts |
| First flashed boot | screen black for at least 30 s with backlight at 30 and CPU busy. Owner then power-cycled it. **Cause unknown**; the next boot showed the UI |
| Playback, six keys, settings saved on power-off | not checked yet |

**Two Rockbox processes cannot share the audio device.** A second instance
started while the first still held ALSA panicked with
`open_hwdev(): Cannot open device plughw:0,0: Device or resource busy`. The
panic screen polls the input devices with timeout 0 in a loop (seen with
`strace`), about 90 % CPU. This happened during a manual test, not at boot.
Also seen with `strace`: Rockbox's tick timer starts a new thread on each
tick (`timer_create` with `SIGEV_THREAD`; 193 `clone` calls in 2 s). That is
a likely part of the idle CPU cost, not yet measured. *Fixed 2026-12-07, see
below.*

A screenshot can be read from `/dev/fb0` (240×320 RGB565, stride 480,
153,600 bytes). It came out all black twice while Rockbox was running, so a
black capture does not prove the panel is black.

## Fixes of 2026-12-07 (patches 0003 and 0004)

Tested on the V1 over ADB by running the new build from `/tmp`, then
flashed at 23:46 on 2026-12-07 (see the end of this section). Keys were injected with `/tmp/presskey` (`work/tools/presskey`).

**Screen would not come back on after "hold power" (confirmed cause).** The
touch driver `hyn_ts` speaks multi-touch protocol A: a finger lifting sends
an empty frame, never a tracking id of -1, so Rockbox never saw a release.
Each time the screen comes back on, `hyn_ts` also reports a touch at exactly
(0,0) and never lifts it (seen in raw `/dev/input/event1` captures). Rockbox
then held `BUTTON_TOPLEFT` down forever, every key became an unmapped combo,
and keys neither lit the screen nor changed the volume. It also posted a
repeat event about every tick. Patch 0003 reads protocol A frames and drops
the (0,0) contact (`touch-mta.c`, host test `tests/test_touch_mta.sh`).

| Check on the V1, 2026-12-07 | Before | After |
|---|---|---|
| Hold power 1.5 s, then a short press, 3 rounds | dark, then stays dark | brightness 0, then 30, every round |
| Phantom key code `04001000` in the trace log | yes | none |
| Threads in the Rockbox process | a new one each tick | 2, steady |
| SIGTERM | crash screen, then about 90 % CPU until SIGKILL | exits in about 1 s, resume position written to `.rockbox/.resume.cfg.new` |

**CPU (confirmed by measurement).** Method: time a fixed shell loop at
`nice 19` with Rockbox stopped (`kill -STOP`), then running; the loss is
Rockbox's real share. `top` and `/proc/*/stat` are not reliable here: the
kernel charges a whole tick to a thread that wakes on the tick.

| State | Before 0004 | After 0004 |
|---|---|---|
| Playing FLAC, screen on | about 13.6 % | about 8.5 % |
| Paused, screen on | not measured | about 2 % |
| Paused, screen off | not measured | about 2 % |

What 0004 changed: one tick thread instead of a thread per tick; SIGTERM
saves and exits; the headphone and USB checks read sysfs at most 10 times a
second instead of 100 each, and the V1 no longer opens the missing
`/sys/class/switch/balance/state` every tick.

**Not checked yet:**
- Holding power 3 s to power off. It would call `/sbin/poweroff` and turn
  the V1 off, so it needs someone at the device. The 2026-12-05 failure of
  this was most likely the phantom touch: it kept a key "held", so the
  3 s hold never finished.
- The volume keys after the fix: `Left Playback Volume` stayed 0 while the
  file list was showing and the setting was at 0 dB (maximum), so the test
  said nothing.
- ALSA prints `snd_pcm_recover) underrun occurred` 3 to 4 times per run.
  Whether that is audible is unknown. *Cause found and fixed on
  2026-12-08: see "ALSA underrun on screen wake".*
- `lcd-linuxfb.c` pans with `FB_ACTIVATE_NOW` instead of `FB_ACTIVATE_VBL`.
  This change was found in the tree on 2026-12-07 with no note of who made
  it or why. Every build tested since has it; it is in patch 0004.

New build: `work/firmware/v1.3/mod-rockbox-fixes/v1.upt` (md5 `f0f7a112…`),
packed with `--patch enable-adb --patch fast-boot --rockbox
work/rockbox/build-v1`, like the build flashed on 2026-12-07 (`v1-fastboot`,
md5 `96adf22e…`). Its `/usr/bin/rockbox` and launcher match the local files.

**Flashed 2026-12-07, 23:46**, over ADB as in `docs/recovery.md`
("Updating without the player"). Battery 100 %, cable in. The md5 read back
from the card matched before the rename. Recovery took the update and the
V1 was back in Rockbox about 35 s after the reboot. Checked after boot:
`/usr/bin/rockbox` md5 `4247927b…` matches `build-v1/rockbox.v1`; the boot
flag reads `ota:kernel` again; 3 rounds of hold 1.5 s / short press gave
brightness 0 then 30 each time; 2 threads; no `I/O error` in `dmesg`.

**The owner's "frequent freezes while changing or listening, sometimes when
the screen goes off, music keeps playing" (reported 2026-12-07): same cause,
confirmed by reproduction.** Touches were injected the way `hyn_ts` sends
them with `work/tools/presstouch` (protocol A frames every 10 ms, then an
empty frame; `presstouch DEV ghost` sends the (0,0) contact).

- Old build (`/usr/bin/rockbox` md5 `966c6321…`, from `v1-fastboot.upt`),
  run from `/tmp`: Next changed the track twice; after **one tap** on the
  screen, Next no longer changed it (3 tries over 6 s) while the music kept
  playing. Any touch, even a palm, therefore looked like a freeze, and the
  ghost touch did the same after every screen-off.
- Flashed build (`4247927b…`): one tap, a 600 ms press and the ghost each
  followed by Next: the track changed every time. Soak: 30 rounds of a tap
  then Next, with a hold-power screen-off, ghost touch and wake every 5th
  round: 30/30 track changes, 6/6 screen cycles right, 2 threads after.
- Without touches, 20 Next presses in a row worked on the flashed build too.

Not ruled out: a freeze with a different cause that these tests do not
trigger. If one still happens, `adb shell` right away and save
`ls -l /proc/$(pidof rockbox)/fd`, `cat /proc/$(pidof rockbox)/status` and
`dmesg | tail -50` before anything else.

## Mono theme, 2026-12-08

A text-only theme written for this repo, now the default of
`tools/v1_rockbox.sh` (details in `rockbox/README.md`, "Mono").

- Confirmed on the V1, with the skins and config bind-mounted from `/tmp`
  over the card's files (nothing written to the card): Now Playing, the
  main menu, the file browser and Settings draw as intended, Korean and
  Vietnamese names included, and taps select the list item under the
  finger.
- Confirmed cause of a layout bug found on the way: a `%Vi` with a name of
  its own is ignored unless the skin also has `%VI(name)`, and lists then
  cover the whole screen. Mono uses `%Vi(-,...)`.
- Not a bug: the clock read 00:0x in the screenshots because they were
  taken just after midnight (the V1's `date` agreed, +07).
- Installed on the card at 00:19 with `THEME=mono tools/v1_rockbox.sh
  theme`: three files written (`config.cfg`, `wps/v1-mono.wps`,
  `wps/v1-mono.sbs`), md5 checked. After a reboot Rockbox started with Mono
  in the file browser. `theme` now stops the launcher before it kills
  Rockbox; without that, the launcher reboots the V1 mid-copy.
- Seen after that reboot, cause not checked: the screen stayed black for
  about 30 s after Rockbox started, until the `Music` folder (thousands of
  files) was listed. Not measured with the old theme. Skins do not read
  directories, so the theme is an unlikely cause.
- Not yet checked: the USB screen, the quick screen, pop-up menus and
  plugins.
- Now Playing redone on 2026-12-08 after feedback that it looked generic
  (`rockbox/README.md`, "Mono"). The new `v1-mono.wps` was written to the
  card at 13:33 (one file, md5 checked) and showed after a reboot.

## Mono overhaul, 2026-12-08 (not on the V1)

- Changed: amber accent (list selection, progress bar, strip line); large
  elapsed time (35-Adobe-Helvetica-Bold, digits only); title and artist
  centred; clock and battery moved to a strip at the top of Now Playing.
- Built on the Mac: `rockbox/build.sh` (new font line), `checkwps` passes
  both skins. Not seen on the V1 yet.
- Not done: nothing written to the card (it is failing). Not flashed. The
  build re-linked `rockbox.v1`, so it is not byte-identical to the flashed
  `1efe5afb…` build.
- Previous Mono is in git history (`v1-mono.*` before this change).

## "Dir buffer is full!", fixed 2026-12-08

Reported by the owner on 2026-12-08: the message came up all the time.

- Confirmed cause: the build declares 6 MiB of memory (`memory=6` in
  `tools/configure`), so `max files in dir` defaults to 1000
  (`apps/settings_list.c`). The card's `Music` folder holds 2173 files, so
  every visit showed the message, and the list stopped after the first 1000
  files read (names such as `(K)NoW_NAME` were missing from it).
- Fix: `max files in dir: 4000` in `rockbox/theme/v1-lite.cfg`, which every
  theme starts from. Cost: 4000 * (52 + 40) bytes = 368 KB of the audio
  buffer. Copied to the card's `config.cfg` at 00:24 (one file, md5
  checked).
- Checked after a reboot: the `Music` list includes the files that were
  missing, and no message was on screen in a capture taken every second
  from boot. Not checked: scrolling to the last file.
- The screen still stays black for about 20 s after Rockbox starts (seen on
  both boots after the change), so that delay is not caused by this limit.

## ALSA underrun on screen wake, fixed 2026-12-08 (patch 0005, flashed)

**Confirmed cause.** The underruns came from waking the screen, nothing
else:

| Check on the V1, 2026-12-08 | Underruns |
|---|---|
| 2 min of FLAC, nothing touched | 0 |
| Pause/resume, hold-power off and on, 5 keys with the screen lit | 0 |
| First key after the backlight timed out | 4/4, about 0.27 s after the key |

- `tempotecv1.h` includes `hibylinux.h`, which defines `HAVE_LCD_ENABLE`. So
  each wake runs `lcd_enable(true)`, which calls `ioctl(FBIOBLANK, UNBLANK)`
  on the main thread.
- The kernel takes 241.5 ms for that (6/6 runs; stack
  `jzfb_blank` → `st7789_8080_8bit_power_on`). Writing `0` to
  `/sys/class/graphics/fb0/blank` takes the same, from blank 1 or 4.
  Blanking takes 13–38 ms.
- The main thread also refills ALSA from its SIGIO handler, and the ALSA
  buffer holds 85 ms (4096 frames at 48 kHz).
- A pan issued during the unblank waits for it (243–258 ms). A normal pan
  takes 16.8 ms (it waits for the panel frame).

**Fix:** `BACKLIGHT_ASYNC_BLANK` (in `tempotecv1.h`;
`target/hosted/backlight-unix.c`, `lcd-linuxfb.c`).

- The main thread only records the blank and PWM state it wants.
- A detached thread with all signals blocked writes `fb0/blank` and the
  PWM. Going dark: PWM first. Lighting up: unblank, pan, then PWM.
- `lcd_enable()` no longer calls `FBIOBLANK`; `redraw()` skips its pan
  while the unblank runs, and the helper pans once it is done.

**Checked on the V1 (build run from `/tmp`, 2026-12-08):**

- 3 wakes after the backlight timeout: 0 underruns (before: 3/3 with the
  same script). 3 keys with the screen lit: 0.
- The backlight came back on after each wake.
- During a wake the helper thread sits in `jzfb_blank`; the main thread is
  never in D state (`work/tools/wchanlog`).

**Not checked yet:**

- With eyes on the screen: that the first frame after a wake is right and
  nothing flashes. Only the framebuffer memory was read.
- Changing the brightness setting while the screen wakes.

**Flashed 2026-12-08, 13:32,** as in `docs/recovery.md` ("Updating without
the player"): `work/firmware/v1.3/mod-rockbox-async/v1.upt` (md5
`e78f4345…`), packed with `--patch enable-adb --patch fast-boot --rockbox
work/rockbox/build-v1` from patches 0001–0005 (they rebuild the exact
`work/rockbox` tree). Battery 92 %, charging. The md5 read back from the
card matched before the rename. Back in Rockbox about 35 s after the
reboot. Checked after boot: `/usr/bin/rockbox` md5 `c15aa055…` matches
the build tested from `/tmp`; the launcher matches; the boot flag reads
`ota:kernel`; 3 threads (main, tick, backlight helper); no `I/O error` in
`dmesg`. Underruns were not measured again on the flashed copy: the
flashed Rockbox's output is not logged, and the binary is the one tested.

**Wrong turns, for the record:** moving only the sysfs write to the helper
changed nothing (3/3 underruns), because the ioctl in `lcd_enable()` ran
first. The second try also left the backlight dark after some wakes; the
likely cause (not proven) is the ioctl changing the blank state behind the
helper's back. Not seen again once the ioctl was removed.


## Picture freezes while music plays, fixed and flashed 2026-12-08

**Report (owner, 2026-12-08):** the screen sometimes freezes after an
accidental touch ("it happens at random"). The picture stays still, the
music keeps playing.

**Ruled out on the V1:**

- The touch decoder. 118 frames from real finger taps, presses and a palm
  (raw `getevent` capture) were replayed through `touch-mta.c`. Its touch
  state matched `BTN_TOUCH` in every frame. A real lift is `BTN_TOUCH 0`,
  `SYN_MT_REPORT`, `SYN_REPORT`, the same as the injector's.
- A busy loop. The CPU was 90 % idle, and the main thread was asleep.

**Cause found in the code, not yet seen on the V1:**

- Patch 0005 set `lcd_unblanking` on every off-to-on request, and only the
  helper thread's unblank cleared it.
- Suppose an off and an on both arrive before the helper wakes, for example
  a touch or key just as the backlight times out. The helper then has
  nothing to unblank, so the flag stays set.
- After that, `redraw()` skips every pan: the backlight stays on and the
  picture freezes.
- `tests/test_backlight_async.sh` builds the real `backlight-unix.c` on the
  Mac, with a stub that holds the helper thread inside a write. Before the
  fix, 3 of its 4 tests failed, the same way on 3 of 3 runs.

**Fix (patch 0006):**

- The flag now means "the main thread wants the panel on, and it is not lit
  yet". It is worked out under `bl_mtx` from the requested state and a
  `panel_lit` flag, which the helper keeps.
- Only the helper pans, once the panel is lit.
- Results: the test passes 10 of 10 runs. `rockbox/build.sh` builds
  `rockbox.v1` (md5 `7a2981ba…`) without warnings.

**Checked on the V1 (build `7a2981ba…` run from `/tmp`, 2026-12-08, 21:39):**

- Method: the launcher was stopped first, so it would not reboot, then the
  flashed Rockbox got SIGTERM. Both stay stopped until the next reboot.
- 6 wakes with a short power press (`/tmp/waketest.sh`, `presskey`).
  - 3 were 3 s after dark (from `lcd_sleep`).
  - 3 were as soon as the PWM read 0.
- Results, every time: `lcd_unblanking=0`, `panel_lit=1`, `fb0` blank 0,
  PWM back to 30.
- After each wake the framebuffer changed within 2 s, so redraws run.
- No underrun lines in Rockbox's output.
- Volume− does not light the screen, in the old build or the new one. That
  is `power_hold_apply()` (selective backlight), not this change.

**Not checked:**

- The race itself on the V1. Its window is shorter than ADB can time; the
  host test covers it.
- With eyes on the screen: whether the first frame after a wake looks right.

**Still to confirm on the V1 (old build):**

- The old build (`c15aa055…`) has a RAM-only recorder (`/tmp/rec.sh`). It
  writes `lcd_unblanking`, `want_blank` and `done_blank` to
  `/tmp/rec/state.log` every 2 s, reading them from `/proc/<pid>/mem` at
  the addresses in that build's `rockbox.elf`.
- During a freeze, `lcd_unblanking=1` with `want_blank=done_blank=0` would
  prove the cause.
- One power press off and one back on should also clear the freeze, since
  the next real unblank clears the flag.

**Flashed 2026-12-08, 21:59**, over ADB as in `docs/recovery.md`
("Updating without the player").

- Package: `work/firmware/v1.3/mod-rockbox-blankfix/v1.upt` (md5
  `1efe5afb…`). Packed from stock 1.3 (`91fd8a5f…`) with `--patch
  enable-adb --patch fast-boot --rockbox work/rockbox/build-v1`.
- Battery was at 100 %. The md5 read back from the card matched before the
  rename.
- Rockbox was back about 35 s after the reboot.
- Checked after boot:
  - `/usr/bin/rockbox` md5 `7a2981ba…` matches the build tested from
    `/tmp`.
  - The launcher matches `tools/device/v1-launcher`.
  - The boot flag reads `ota:kernel`.
  - Rockbox runs 3 threads.
  - `dmesg` has no `I/O error`.
- Committed afterwards as patch 0006. Patches 0001 to 0006, applied with
  `git am` to the pin in a scratch clone, rebuild `work/rockbox`'s exact
  tree (`6ddc631f…`).
- The recorder and `/tmp/blstate.sh` were lost on the reboot. The old
  build they were made for is no longer on the V1.

