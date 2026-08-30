# V1 Rockbox: hold power to turn the screen off, hold longer to power off

Short design, 2026-12-04. Approved by the owner on 2026-12-05 ("Duyệt,
build đi"), including the two calls marked "my call" below.

Scope agreed by the owner on 2026-12-04 ("all of those, tôi cần nó nhẹ và
nhanh nhất có thể"): screen off, power off by holding power, the slowness
and freezes, and the missing HiBy features, all as light as possible. This
doc is the first of three pieces of work; the other two are the slowness
and freezes (measure first), then the missing HiBy features.

**Status 2026-12-07:** built and flashed on 2026-12-05. On the device the
screen stayed dark after a hold: the touch screen's ghost touch, not this
design (fixed by patch 0003). Power off by a 3 s hold is still untested.

## Why

The owner carries the V1 in a bag while it plays. Rockbox on the V1 has no
way to turn the screen off by hand: short-press power is Back (lists) and
Menu (Now Playing), and Power+Vol+ is keylock, which leaves the screen on.
The owner also reports that the screen "keeps running", so the automatic
timeout may not turn the panel off either (not yet checked on the device).

## Goals

- Hold power for about 1 second: the screen turns off. Works on every screen.
- With the screen off, Play, Next/Prev and volume still control playback and
  do not turn the screen on.
- A short press of power turns the screen back on (and does nothing else).
- The automatic timeout turns the screen off too.
- "Off" means the panel is dark (backlight off), not just a black picture.
- Keep holding power, to about 3 seconds: the V1 powers off (settings saved).
  Holding past 1 s must not turn the screen back on on the way.

## Anti-goals

- Anything that costs CPU or RAM while idle. The owner wants Rockbox as
  light and fast as possible; the hold check is a tick compare per key read.

## Non-goals

- The slowness, freezes and missing HiBy features: separate pieces of work,
  after this one.

## Approaches (owner chose 1)

1. **Hold power about 1 s = screen off; short press stays Back.** Nothing
   the owner already uses changes. Chosen.
2. Short press = screen off, like HiBy. Back would have to move to another
   key, and every key already has a job (Prev held scrolls, Play held opens
   the context menu).
3. Double press = screen off. Every Back would wait about 0.3 s for a
   possible second press.

## Design

- **Hold detection in the V1 button driver** (Rockbox firmware, our patch).
  When power has been down for 1 s (`HZ` ticks), call `backlight_off()` once
  per press. The release then follows repeats, so the keymap's short-press
  Back (`BUTTON_POWER|BUTTON_REL` after `BUTTON_POWER`) does not fire. Doing
  it in the driver makes it work in every screen and plugin, with no keymap
  entry per context.
- **Power off:** Rockbox already has hold-to-power-off (`HAVE_SW_POWEROFF`
  in `firmware/drivers/button.c`, `POWEROFF_BUTTON`/`POWEROFF_COUNT` in the
  R1 `button-target.h`), but `tempotecv1.h` does not enable it. Enable it,
  with `POWEROFF_COUNT` chosen from the repeat schedule (first repeat at
  0.30 s, then 0.16 s shrinking to 0.05 s) so it fires at about 3 s; that is
  about 41. Also define `HAVE_POWEROFF_WHILE_CHARGING` (my call: otherwise
  holding power does nothing while the cable is in, which looks broken).
  Hosted `power_off()` runs `/sbin/poweroff` (busybox, present on the V1)
  and then waits, so the launcher does not reboot the V1. Not yet seen on
  the device: that `/sbin/poweroff` really powers the V1 off.
- So that power repeats after the screen goes off still reach the power-off
  count, the driver keeps reporting power; whatever stops those repeats from
  waking the screen is the builder's choice (constraint above).
- **Keys with the screen off:** set `No Backlight On Selected Actions: on`
  and its mask (play/pause, skip, seek, volume) in `rockbox/theme/v1-lite.cfg`,
  plus `bl_filter_first_keypress: on`, so the first press of any other key
  (power included) only wakes the screen.
- **Timeout:** set `backlight timeout` in `v1-lite.cfg` to 30 s (my call; the
  owner can change it in Settings).
- **Panel really dark:** on the device, check what `backlight_hw_off()` does
  today (it writes 1 to `/sys/class/graphics/fb0/blank`, and does not touch
  the PWM brightness). If the panel stays lit, also write 0 to
  `/sys/class/backlight/backlight_pwm0/brightness` when off and restore the
  setting when on, in the V1 path only.
- Ship as a new Rockbox build in a new `.upt`, flashed over ADB
  (`docs/recovery.md`, "Updating without the player"); the theme change goes
  to the card with the build.

## Left to the builder

- The exact mask bits for the selective actions (from `apps/settings.h` /
  the setting's code), and whether the V1 needs a driver-side debounce.
- How to test the hold timing off-device (a unit test for the hold logic if
  it can be split out of the driver; otherwise a timed check on the V1).
