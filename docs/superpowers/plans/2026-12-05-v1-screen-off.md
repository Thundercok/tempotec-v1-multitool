# V1 screen off and power off by holding power: implementation plan

> **Superseded (2026-12-09):** Tasks 1 and 2 were done as Rockbox patch 0002 (`tests/test_power_hold.sh` passes); Task 3's V1 checks were not recorded here. Rockbox was then replaced by the C player, which has its own power-key screen-off (`player/README.md`). The check boxes below were never ticked. Kept for history.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Holding power about 1 s turns the V1's screen truly dark, holding
about 3 s powers the V1 off, and playback keys work with the screen dark.

**Architecture:** A small state machine (`power-hold.c`) filters the key
bitmap in the hosted input driver: it hides power while it is held, turns the
screen off at 1 s and powers off at 3 s, and reports a short press on release.
The hosted backlight driver also sets the PWM to 0 when off. V1 defaults turn
on selective backlight and "first keypress only wakes".

**Tech Stack:** Rockbox C (hosted target `tempotecv1`), patches in
`rockbox/patches`, build in the colima VM, `.upt` via `tools/upt_pack.py`.

**Spec:** `docs/superpowers/specs/2026-12-04-v1-screen-off-design.md`

## Found while planning (2026-12-05), changes to the spec's "how"

- **Why the screen "keeps running":** the timeout already fires after 15 s
  (Rockbox default), but `backlight_hw_off()` only writes 1 to
  `fb0/blank`. Checked over ADB: with blank 1 or 4,
  `backlight_pwm0/actual_brightness` stays at 30. Writing 0 to
  `brightness` gives `actual_brightness` 0. So off must also write PWM 0.
- **Settings go in as V1 defaults in code, not in `v1-lite.cfg`:** the
  card's `config.cfg` has none of these keys, so changed defaults apply
  without writing to the failing card.
- **Selective backlight needs help:** `button_tick()` calls `backlight_on()`
  on every press. Only the action system's "ignore backlight_on" flag stops
  that, and it expires 5 s after the last key. So the driver re-arms the
  flag (`backlight_on_ignore(true, 5*HZ)`) on each new press while the screen
  is off, and the action system decides.
- **Selective actions only apply in Now Playing, FM and the main menu**
  upstream. For the V1, add the file browser (`CONTEXT_TREE`) and lists
  (`CONTEXT_LIST`), so volume works dark there too. Next/Prev/Play in a list
  move or open things, so there they only wake the screen.
- **Power off is done by the filter**, not by `HAVE_SW_POWEROFF`, because
  the filter hides power from `button_tick()` once it is held.

## Global Constraints

- Hold thresholds: screen off at `HZ` ticks (1 s), power off at `3*HZ`.
- Backlight timeout default on the V1: 30 s.
- Selective mask: `SEL_ACTION_VOL|SEL_ACTION_PLAY|SEL_ACTION_SEEK|SEL_ACTION_SKIP|SEL_ACTION_NOUNMAPPED` (31).
- No CPU cost while idle: the filter is a few compares per key read.
- Never write to the card except the `.upt`. No `csreg ... w`.

## Review Focus

1. Power plus another key (keylock is Power+Vol+): must still reach the keymap.
2. Short power press with the screen dark: wakes only, no Back or Menu.
3. Releasing power after the screen went off: no Back, no wake.
4. Power held while charging: still powers off.
5. Brightness changed in Settings, then off and on: the new value comes back.

---

### Task 1: Hold filter (`power-hold.c`) with a host test

**Files:**
- Create: `work/rockbox/firmware/target/hosted/hiby/tempotecv1/power-hold.{c,h}`
- Create: `tests/test_power_hold.c`, `tests/test_power_hold.sh`

**Interfaces:**
- Produces: `struct power_hold { int state; long down; int event; }`,
  `int power_hold_filter(struct power_hold *ph, int buttons, long tick)`
  returning the bitmap to report and setting `ph->event` to
  `POWER_HOLD_NONE`, `POWER_HOLD_SCREEN_OFF` or `POWER_HOLD_POWER_OFF`
  (each fires once per press). Constants `POWER_HOLD_BUTTON`,
  `POWER_HOLD_KEYS`, `POWER_HOLD_OFF_TICKS`, `POWER_HOLD_POWEROFF_TICKS`.

- [ ] Tests: short press reported as press then release, only on release;
  1 s hold gives one SCREEN_OFF and no power report, ever; 3 s gives one
  POWER_OFF; power + Vol+ before 1 s reports both; other keys pass
  untouched; tick wrap does not misfire.
- [ ] Run `tests/test_power_hold.sh`: fails (no source), then passes.

### Task 2: Wire it into Rockbox

**Files:**
- Modify: `firmware/target/hosted/button-devinput.c` (filter the bitmap,
  call `backlight_off()` / `sys_poweroff()`, re-arm the ignore flag on new
  presses while the screen is off)
- Modify: `firmware/target/hosted/backlight-unix.c` (PWM 0 when off, last
  brightness restored when on, behind `BACKLIGHT_OFF_ZEROES_PWM`)
- Modify: `firmware/export/config/tempotecv1.h` (`HAVE_POWER_HOLD_SCREEN_OFF`
  outside the bootloader, `BACKLIGHT_OFF_ZEROES_PWM`,
  `HAVE_POWEROFF_WHILE_CHARGING`)
- Modify: `firmware/SOURCES`, `apps/settings_list.c` (V1 defaults),
  `apps/action.c` (tree and list contexts on the V1)

- [ ] `rockbox/build.sh` passes; `rockbox/check_glibc.sh` passes.
- [ ] Commit in `work/rockbox`, regenerate `rockbox/patches`, check
  `rockbox/apply.sh` rebuilds the same tree.

### Task 3: Ship and check on the V1

- [ ] Build the `.upt` (`tools/upt_pack.py --rockbox`), flash over ADB
  (`docs/recovery.md`, "Updating without the player").
- [ ] Over ADB: after the timeout, `actual_brightness` is 0.
- [ ] Owner presses: hold 1 s (dark), Vol and Play in Now Playing (stay
  dark), short power (wakes only), hold 3 s (V1 off, and stays off).
- [ ] Update `docs/rockbox.md`, `HANDOFF.md`, the spec's status.
