# Doom on the V1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Play shareware Doom on the TempoTec V1 from Tools > Doom, with a touch stick and the V1's keys.

**Architecture:** `doom/` holds a small GPL-2.0 port of `doomgeneric`, built as its own program. Input, picture and mixer logic are pure C files tested on the Mac; two thin backends (host, V1) do the I/O. The player only checks, stops its sound, starts the program and waits.

**Tech Stack:** C (gnu99), doomgeneric, ALSA, Linux fbdev and evdev, POSIX sh, the existing V1 cross toolchain in Docker.

**Spec:** [doom-design.md](doom-design.md)

**Status (2026-12-25):** not started. Plan only, on the owner's word.

## Global Constraints

- doomgeneric commit: `e257a09527062bfb986b6e5e0780839b6cbd5b71`.
- `doom1.wad`: 4,196,020 bytes, SHA-1 `5b2e249b9c5133ec987b3ea77596381dc0d6bc1d`. Never in git or in a firmware image.
- **Ask the owner before any download** (source, WAD). State the URL and size.
- Newest glibc symbol: 2.22. No `powf`.
- ALSA period: 11 ms or longer.
- Doom RSS: 12 MB or less.
- **No commits** unless the owner asks; then only through `.commit-cat/commit-cat commit`, with no AI attribution. Each task ends with its tests passing, not with a commit.
- One install on the V1, in Task 8, only after the owner says yes.
- Other sessions edit `player/`. Until Task 7, touch only `doom/`. In Task 7, re-read each file right before editing, keep edits minimal, and find places by function name (line numbers move).
- Do not write to existing docs until Task 8.

## Review Focus

1. **Doom started right after boot, before any music:** the DAC is still at full level. It must start at the player's volume, never louder. (Task 7)
2. **A very quick tap on Prev:** one shot is fired, not zero. (Task 4)
3. **A key or thumb still down when a menu opens or the screen sleeps:** nothing stays stuck; the marine does not keep walking or firing. (Task 4)
4. **Card pulled out, or no `doom1.wad`:** a clear message and a working player, no black screen. (Tasks 7, 8)
5. **Doom crashes or is killed with the screen dark:** the player comes back lit, repainted, and does not power off from a stale idle clock. (Tasks 7, 8)

## Files

| File | Job |
|---|---|
| `doom/fetch.sh` | Gets doomgeneric at the pinned commit; `--wad` gets and checks the WAD |
| `doom/Makefile` | `host`, `check`, `device`, `clean` |
| `doom/README.md`, `doom/COPYING` | Build, install, GPL-2.0 text |
| `doom/compat/SDL_mixer.h` | Empty, so `i_sound.c` compiles with `FEATURE_SOUND` |
| `doom/src/main.c` | Start, main loop, `DG_*` functions, menu state for the pad |
| `doom/src/plat.h` | What a backend must provide |
| `doom/src/plat_host.c` | Fake clock, scripted input, picture dumps |
| `doom/src/plat_v1.c` | Framebuffer, evdev, brightness, ALSA thread |
| `doom/src/blit.c/.h` | Turn and stretch the picture |
| `doom/src/touch.c/.h` | Touch events to finger down/x/y |
| `doom/src/pad.c/.h` | Keys and finger to Doom keys |
| `doom/src/mix.c/.h` | Sound effects to 44.1 kHz stereo |
| `doom/src/snd.c` | `DG_sound_module`, and a silent `DG_music_module` |
| `doom/tests/` | `test_blit.c`, `test_touch.c`, `test_pad.c`, `test_mix.c`, `run_host.sh`, `scripts/*.txt` |
| `player/src/doom_launch.c/.h`, `player/tests/test_doom_launch.c` | Check, start, wait |

---

### Task 1: Doom runs on the Mac without a window

**Files:** Create `doom/fetch.sh`, `doom/Makefile`, `doom/.gitignore` (`build/`), `doom/README.md`, `doom/COPYING`, `doom/compat/SDL_mixer.h`, `doom/src/main.c`, `doom/src/plat.h`, `doom/src/plat_host.c`, `doom/src/snd.c`, `doom/tests/run_host.sh`, `doom/tests/scripts/boot.txt`

**Interfaces, produces (`plat.h`):**

```c
int  plat_open(void);                 /* 0 ok; before doomgeneric_Create */
void plat_close(void);                /* safe to call twice */
uint32_t plat_ms(void);               /* stands still while asleep */
void plat_wait(uint32_t ms);
void plat_frame(const uint32_t *px);  /* 320x200, 0x00RRGGBB */
void plat_input(void);                /* reads devices, feeds the pad */
void plat_sleep(void);                /* returns when woken; exits after 60 min */
```

- [ ] **Step 1: Ask the owner for both downloads.** Source: `https://github.com/ozkl/doomgeneric`. WAD: the `doom-wad-shareware` 1.9.fixed-5 `.deb` (about 1.3 MB) from `packages.debian.org/sid/doom-wad-shareware`. Stop here without a yes.
- [ ] **Step 2: Write `fetch.sh`.** Source goes to `build/doomgeneric`, checked out at the pinned commit; fail if `git rev-parse HEAD` differs. `--wad` takes the file out of the `.deb` into `build/doom1.wad`; delete it and exit 1 if the size or SHA-1 differs.
- [ ] **Step 3: Check the names this plan relies on**, which came from reading, not building:

```bash
cd doom/build/doomgeneric/doomgeneric && grep -nE "menuactive|messageToPrint|messageNeedsInput|saveStringEnter|saveSlot|savegamestrings" m_menu.c doomstat.h && grep -nE "key_(next|prev)weapon" m_controls.c && grep -nE "0xe[01]" doomkeys.h
```

Expected: the menu names are not `static`; both weapon keys are 0; no key uses `0xe0` or `0xe1`. If a menu name is `static`, `fetch.sh` applies `doom/patches/0001-menu-state.patch`, which only removes that word. If a code is taken, choose two free ones below 256.

- [ ] **Step 4: Write `boot.txt` and `run_host.sh`.** Script lines: `MS press KEY HOLD_MS`, `MS touch X Y`, `MS lift`, `MS state`, `MS shot NAME`, `MS end`. KEY is `play next prev volup voldown power`. `state` prints one line: `state=LEVEL menu=0 e=1 m=1 x=.. y=.. weapon=.. health=..`. In this task only `state`, `shot` and `end` need to work. `boot.txt`: `3000 state`, `3000 shot title`, `3100 end`. Expect exit 0, a `state=DEMOSCREEN` or `state=LEVEL` line (the title may be playing a demo), and a dump with more than 16 different colours. Without the WAD, print `SKIP: no build/doom1.wad` and exit 0.
- [ ] **Step 5: Run it, see it fail.** `sh doom/tests/run_host.sh` → `v1doom_host` not found.
- [ ] **Step 6: Write the Makefile and the code.**
  - Objects: the upstream Makefile's `SRC_DOOM` list without `doomgeneric_xlib.o`, plus ours.
  - Flags: `-O2 -std=gnu99 -DNORMALUNIX -DLINUX -DSNDSERV -D_DEFAULT_SOURCE -DFEATURE_SOUND -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -Icompat`. `-Wall -Wextra` for our files only.
  - `main.c`: usage `doom WAD SAVE_DIR [-rot 90|270] [-nosound]`. It calls `chdir(SAVE_DIR)` (saves go to `./.savegame/`), then `doomgeneric_Create` with `-iwad WAD -nogui` (plus `-nosound` if given), then loops `plat_input(); doomgeneric_Tick();`.
  - `snd.c`: every function in both modules exists and does nothing. Doom calls them without checking for NULL. Define any variable the linker misses because `i_sdlsound.c` is left out.
  - Host clock: `plat_wait` adds to a counter, so runs are repeatable.
- [ ] **Step 7: Run it again.** `make -C doom host && sh doom/tests/run_host.sh` → `PASS boot`. If upstream code does not build on macOS, run the same target in `debian:stable-slim`, as `player/Makefile` does for `check-elf`.

### Task 2: The picture, turned and stretched

**Files:** Create `doom/src/blit.c/.h`, `doom/tests/test_blit.c`. Modify `plat_host.c` (dumps are now the 240x320 panel).

**Interfaces, produces:**

```c
/* src: 320x200 0x00RRGGBB. dst: 240x320 RGB565, stride in pixels.
 * rot 90: the picture's top is at the panel's right edge. 270: at its left. */
void blit_panel(uint16_t *dst, int stride, const uint32_t *src, int rot);
/* Panel point to picture point (320x240 space), for the same rot. */
void blit_unrotate(int px, int py, int rot, int *x, int *y);
```

- [ ] **Step 1: Write `test_blit.c`** with these checks:
  - rot 90: picture (0,0) lands on panel (239,0); (319,0) on (239,319); (0,199) on (0,0).
  - rot 270: (0,0) lands on (0,319); (319,199) on (239,0).
  - Every one of the 76,800 panel pixels is written; with stride 256, the 16 extra columns are untouched.
  - Each source row fills 1 or 2 panel columns, 240 in all.
  - `0xFF0000`, `0x00FF00`, `0x0000FF` become `0xF800`, `0x07E0`, `0x001F`.
  - `blit_unrotate(239,0,90)` gives (0,0); `blit_unrotate(0,319,270)` gives (0,0).
- [ ] **Step 2: Run, see it fail.** `make -C doom check` → `blit.h` missing.
- [ ] **Step 3: Write `blit.c`.** Source row = `y * 5 / 6`. Walk the panel row by row, so writes to the framebuffer stay in order.
- [ ] **Step 4: Run.** `make -C doom check` → pass. Then `run_host.sh`, turn the dump into a PNG with `python3 player/tests/raw_to_png.py 240 320 FILE.raw`, and **look at it**: the title picture lies on its side, whole and in the right colours.

### Task 3: Reading the finger

**Files:** Create `doom/src/touch.c/.h`, `doom/tests/test_touch.c`

**Interfaces, produces:**

```c
typedef struct { int down, x, y; int cx, cy, got, fx, fy; } touch_t;
void touch_init(touch_t *t);
/* One evdev event. 1 when a frame ended: down/x/y are then current. */
int touch_event(touch_t *t, int type, int code, int value);
```

- [ ] **Step 1: Write `test_touch.c`.** Define the evdev numbers in the test, since macOS has no `linux/input.h` (`EV_SYN` 0, `SYN_REPORT` 0, `SYN_MT_REPORT` 2, `EV_ABS` 3, `ABS_MT_POSITION_X` 0x35, `ABS_MT_POSITION_Y` 0x36):
  - X 100, Y 200, MT_REPORT, REPORT → returns 1, down at (100,200).
  - then MT_REPORT, REPORT → down 0.
  - X 0, Y 0, MT_REPORT, REPORT → down 0 (the false touch).
  - a real touch, then a (0,0) frame → down 0, not stuck.
  - X 0, Y 50 → down at (0,50): only exactly (0,0) is false.
  - a lone REPORT with no MT_REPORT → returns 0, state unchanged.
- [ ] **Step 2: Run, see it fail. Step 3: Write `touch.c`. Step 4: Run, see it pass** (`make -C doom check`). `archive/rockbox/patches/0003-*.patch` has a working parser for the same driver.

### Task 4: Keys and thumb to Doom keys

**Files:** Create `doom/src/pad.c/.h`, `doom/tests/test_pad.c`, `doom/tests/scripts/play.txt`, `doom/tests/scripts/save.txt`. Modify `main.c`, `plat_host.c`, `run_host.sh`.

**Interfaces:** consumes `blit_unrotate`. Produces:

```c
typedef enum { PK_PLAY, PK_NEXT, PK_PREV, PK_VOLUP, PK_VOLDOWN, PK_POWER, PK_N } pad_key_t;
typedef enum { PAD_NONE, PAD_SLEEP, PAD_QUIT } pad_cmd_t;
typedef struct {
    int menu;            /* menuactive */
    int question;        /* messageToPrint && messageNeedsInput */
    int naming_empty;    /* typing a save name, and it is empty */
    char level[8];       /* "E1M3" */
} pad_ctx_t;
#define PAD_KEY_NEXTWEAPON 0xe0
#define PAD_KEY_PREVWEAPON 0xe1
#define PAD_MIN_HOLD_MS 60
#define PAD_QUIT_MS 1000
#define PAD_DEAD_PX 12
#define PAD_RUN_PX 45
void pad_init(pad_t *p, int rot);
void pad_button(pad_t *p, pad_key_t k, int down, uint32_t ms, const pad_ctx_t *c);
void pad_touch(pad_t *p, int down, int px, int py, uint32_t ms);   /* panel pixels */
void pad_tick(pad_t *p, uint32_t ms);          /* late releases, Power hold */
int  pad_get(pad_t *p, int *pressed, unsigned char *key);          /* for DG_GetKey */
pad_cmd_t pad_command(pad_t *p);               /* reading it clears it */
void pad_release_all(pad_t *p);                /* queues a release for all that is down */
```

- [ ] **Step 1: Write `test_pad.c`**, one check per line:

| Given | Expect from `pad_get` |
|---|---|
| Game: Prev, Play, Vol+, Vol-, Next down | `KEY_FIRE`, `KEY_USE`, `0xe0`, `0xe1`, `KEY_ESCAPE` pressed |
| Menu: the same | `KEY_BACKSPACE`, `KEY_ENTER`, `KEY_UPARROW`, `KEY_DOWNARROW`, `KEY_ESCAPE` |
| Question: Play | `'y'` |
| `naming_empty`, level `E1M3`: Play | `e 1 m 3`, each down and up, then `KEY_ENTER` |
| Prev down at 0, up at 5 ms | release comes at the first tick at or after 60 ms, not before |
| Prev down in the game, a menu opens, Prev up | the release is `KEY_FIRE`, not `KEY_BACKSPACE` |
| Prev held, then Play down and up | `KEY_FIRE` stays down throughout |
| Finger down, moved 11 px | nothing |
| 13 px towards the picture's top (for rot 90 and 270) | `KEY_UPARROW` |
| 30 px up and 30 px left | `KEY_UPARROW` and `KEY_LEFTARROW` |
| 46 px up, then back to 20 px | `KEY_RSHIFT` down, then up, `KEY_UPARROW` still down |
| Finger lifts | every stick key released |
| Two buttons and the stick down, `pad_release_all` | a release for each, then nothing on real key-up |
| Power down 200 ms, up | `PAD_SLEEP` once |
| Power down 1000 ms | `PAD_QUIT` while still held; the later key-up gives nothing |

- [ ] **Step 2: Run, see it fail. Step 3: Write `pad.c`.** Remember which code each button sent, and release that code. The queue holds 64 entries; if it is full, drop presses, never releases.
- [ ] **Step 4: Run.** `make -C doom check` → pass.
- [ ] **Step 5: Wire `main.c`.** Before `doomgeneric_Create`, set `key_nextweapon` and `key_prevweapon` to the two codes. `DG_GetKey` calls `pad_get`. `PAD_SLEEP`: `pad_release_all`, let one tick run so Doom sees the releases, then `plat_sleep()`. `PAD_QUIT`: `plat_close(); exit(0)`.
- [ ] **Step 6: Add two host scripts.**
  - `play.txt`: Play four times (menu, New Game, episode, skill), wait for the level, `state`, drag 60 px up for 1 s, lift, `state`. Expect `state=LEVEL menu=0 e=1 m=1`, and x or y changed.
  - `save.txt`: the same start, then Next, down to Save Game, Play, Play, Play. Expect `.savegame/doomsav0.dsg` in the save folder, with the text `E1M1` in its first 24 bytes (compare without case).
- [ ] **Step 7: Run.** `sh doom/tests/run_host.sh` → `PASS boot`, `PASS play`, `PASS save`.

### Task 5: Sound effects

**Files:** Create `doom/src/mix.c/.h`, `doom/tests/test_mix.c`. Modify `snd.c`, `plat.h`, `plat_host.c`.

**Interfaces, produces:**

```c
#define MIX_RATE 44100
#define MIX_CH 16
/* Checks a Doom sound lump. 0 ok: 8-bit unsigned samples, their count and rate. */
int  mix_lump(const uint8_t *d, size_t len, const uint8_t **pcm, unsigned *n, unsigned *rate);
void mix_start(int ch, const uint8_t *pcm, unsigned n, unsigned rate, int vol, int sep);
void mix_params(int ch, int vol, int sep);   /* vol 0..127, sep 0..254 */
void mix_stop(int ch);
int  mix_playing(int ch);
void mix_render(int16_t *out, unsigned frames);     /* stereo; silence if idle */
/* plat.h: */
int  plat_sound(int on);   /* starts or stops calling mix_render; 0 ok */
```

- [ ] **Step 1: Write `test_mix.c`:**
  - Lump: bytes `03 00`, rate 11025, length L: samples start at offset 24, count L - 32. Refused: a wrong first byte, under 8 bytes, L over `len - 8`, L of 48 or less.
  - 1,000 samples at 11025 Hz play for 4,000 output frames (±4), then `mix_playing` is 0.
  - `sep` 0 is left only, 254 is right only, 127 is equal on both sides within 2 %.
  - 16 channels at full volume, all at 255: output stops at 32767 and never wraps negative.
  - `mix_stop` in the middle: the next render is silence.
- [ ] **Step 2: Run, see it fail. Step 3: Write `mix.c`**, integers only: left = `(254 - sep) * vol / 127`, right = `sep * vol / 127`, linear steps between samples, and a limit at the 16-bit ends. One mutex guards the channels.
- [ ] **Step 4: Fill in `snd.c`.** Lump name: `"ds"` + the effect's name, or its `link`'s. Load lumps with `PU_STATIC`, because the sound thread reads them while Doom's memory manager may move or free others.
- [ ] **Step 5: Run.** `make -C doom check && sh doom/tests/run_host.sh` → pass. Add to `play.txt`: one Prev press, after which the host's loudest rendered sample is over 1,000.

### Task 6: The V1 backend

**Files:** Create `doom/src/plat_v1.c`. Modify `doom/Makefile` (`device`).

- [ ] **Step 1: Write `plat_v1.c`:**
  - **Input first.** Open `/dev/input/event0`, `event1`, `event2` without blocking and `EVIOCGRAB` each, before Doom loads, so nothing reaches the player. Map `KEY_PLAYPAUSE`, `KEY_NEXTSONG`, `KEY_PREVIOUSSONG`, `KEY_VOLUMEUP`, `KEY_VOLUMEDOWN`, `KEY_POWER`. Ignore value 2 (repeat). If `event1` fails, go on with keys only.
  - **Screen.** `/dev/fb0`; exit 3 unless it is 240x320 at 16 bpp, 5-6-5 with red on top. Draw to the hidden page, then `FBIOPAN_DISPLAY` to it (`v1_display.c` does the same). With one page only, draw there. `plat_close` pans back to 0.
  - **Sound.** One thread, `hw:0,0`, `S16_LE`, 44100, 2 channels, `snd_pcm_set_params` with 60,000 µs. Read the period back; if it is under 11 ms, close and try 100,000 µs. On an underrun, `snd_pcm_recover`; after 8 failures in a row, stop the thread. **Never touch the mixer controls**: the player has set the volume.
  - **Sleep.** Save `/sys/class/backlight/backlight_pwm0/brightness`, write 0, stop the sound, wait on `event0` for a Power press, swallow its release, write the brightness back. The clock stands still meanwhile. After 60 minutes: restore, `exit(0)`.
  - `plat_close` restores the brightness, closes everything, and is registered with `atexit`.
- [ ] **Step 2: Build it.**

```bash
docker run --rm -v "$PWD":/repo -v "$HOME/x-tools":/work -w /repo/doom -e PATH=/work/v1/bin:/usr/sbin:/usr/bin:/sbin:/bin v1-toolchain make device CC=mipsel-linux-gnu-gcc
```

Expected: `doom/build/doom.v1`, with no warnings from our files.

- [ ] **Step 3: Check the binary.** Run `sh player/tools/elf_report.sh doom/build/doom.v1` in the same container. Expected: nothing newer than `GLIBC_2.22`, and under 2 MB.
- [ ] **Step 4: Run `make -C doom check` again** → still passes.

### Task 7: Tools > Doom in the player

**Files:** Create `player/src/doom_launch.c/.h`, `player/tests/test_doom_launch.c`. Modify `player/Makefile` (`CORE`, `UNIT_TESTS`, the test's rule), `player/.gitignore`, `player/src/ui.c`, `player/tests/render_ui.c`.

**Interfaces, produces:**

```c
/* 0 if Doom can start; else -1 and a short reason for a toast. */
int doom_check(const char *bin, const char *wad, char *why, size_t cap);
/* Starts Doom and waits. Its exit code, or -1 if it did not start or crashed. */
int doom_run(const char *bin, const char *wad, const char *save_dir, int rot, int sound);
```

- [ ] **Step 1: See what others have changed.** `git status --short player`, then read `open_tile`, `hgroups`, `tile_names`, `subs`, `N_TILES`, `btdac_begin` and `usb_begin_common` as they are now. If another session is editing `ui.c`, stop and ask the owner.
- [ ] **Step 2: Write `test_doom_launch.c`**, with small shell scripts in a temp folder standing in for Doom:
  - no program → `Doom is not installed`; no WAD → `Put doom1.wad in the card's doom folder`; a WAD that does not start with `IWAD` → `doom1.wad is damaged`.
  - a stand-in that writes down its arguments gets exactly `WAD SAVE_DIR -rot 90`, plus `-nosound` when `sound` is 0. Use a path with a space and a quote in it.
  - exit 0 → 0; exit 3 → 3; a stand-in that kills itself with SIGSEGV → -1.
  - `save_dir` is created if missing.
  - a file the test holds open as descriptor 9 is closed in the child.
- [ ] **Step 3: Run, see it fail. Step 4: Write `doom_launch.c`**: `fork`, close 3 and up, output to `/tmp/doom.log` (emptied at each start), `execv`, no shell; `waitpid` again on `EINTR`. In the child on Linux, `prctl(PR_SET_PDEATHSIG, SIGTERM)`.
- [ ] **Step 5: Run.** `make -C player check` → pass.
- [ ] **Step 6: Add the row to `ui.c`.** Next free tile number, name `Doom`, line below it `Shareware, episode 1`, last in the TOOLS group. The new `doom_begin()`, in this order:
  1. `doom_check`; on failure, toast the reason and stop.
  2. Bluetooth headphones not off, or Bluetooth DAC on → toast `Turn Bluetooth audio off first`. USB DAC on → `Stop USB DAC first`.
  3. Let go of playback the way `usb_begin_common` does (position, queue, resume, `engine_halt`), then `siggen_stop()`, `audio_close()`, `ui_sleep_set(0)`.
  4. `audio_init()`, then `sound = audio_set_volume(engine_volume(), VOL_MAX, 0, 0)`.
  5. `doom_run(...)`: program `/usr/data/player/bin/doom` (`PLAYER_DOOM` overrides it, for tests), WAD `<root>/doom/doom1.wad`, saves `/usr/data/player/doom`.
  6. Afterwards: `gfx_invalidate()`, `backlight_level(...)` with the saved brightness, `ui_mark()` with the time now, `dirty = 1`. Result not 0 → toast `Doom stopped: /tmp/doom.log`.
- [ ] **Step 7: Add checks to `render_ui.c`:** the row shows in Tools; with no WAD, Play toasts the reason and the screen is still `group`; with a stand-in, Play returns to `group`, the engine is stopped, and 60 s of `ui_tick` afterwards does not start a power-off.
- [ ] **Step 8: Run.** `make -C player test` → all pass. Look at the Tools PNG.

### Task 8: On the V1

Needs the owner's yes, their answer on which edge the keys are, and no other session using ADB.

- [ ] **Step 1: Set the turn** (90 or 270) in `doom_begin()` so the keys sit under the right hand, and rebuild both programs.
- [ ] **Step 2: Install.** Check first: `df` shows 3 MB or more free on `/usr/data`. Keep the old player as `player.bak`. Push `doom` and `player` to `/usr/data/player/bin/` as `*.new`, then `mv`. Push the WAD to `<card>/doom/` and compare its SHA-1. Reboot, since a second player will not start beside the first.
- [ ] **Step 3: Check over ADB.** Keys can be injected into `event2` and `event0`; `work/tools/presstouch` sends touches.

| Check | Pass |
|---|---|
| Fresh boot, no music played, volume 3, start Doom | DAC registers `0x090001` and `0x090002`, read with `work/tools/csreg.c`, hold `(VOL_MAX - 3) * 6`, not 0. `amixer` cannot show this: it always reads back 0 (`audio.c`) |
| Speed, first level, 60 s | 35 steps and at least 25 pictures a second, printed to the log at exit |
| `VmRSS` of `doom` | 12 MB or less |
| Sound breaks in the log after 30 min | 0 |
| Held Power; `kill -9` while asleep | the player is back, lit, and its keys work |
| Keys pressed in Doom | none act in the player afterwards |
| WAD renamed away | the toast, no black screen |

- [ ] **Step 4: If pictures are under 25 a second,** draw every second frame in `DG_DrawFrame` and measure again. Write down both numbers.
- [ ] **Step 5: Write it down.** Measured numbers in `docs/doom-design.md`; the touch facts in `docs/hardware.md`, where the touch line is thin today; the new row in `player/README.md`; the install steps in `doom/README.md`.

**Done 2026-12-29:** Tasks 1 to 7, and the measuring of Task 8. Installed the same day. Left: the checks that need a person.
