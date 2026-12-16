# QuickPick (macOS)

Two ways to drive the V1's player from the Mac:

- **Player window** (opens at launch, or menu-bar `V1` → Open Player): the
  cover large on a backdrop blurred from it and tinted by its colour, title,
  artist, album, format, a live scrubber (drag to seek), transport, volume,
  and EQ / crossfeed / ReplayGain. Polls `status` once a second while open.
  Keys: Space play/pause, ⌘← ⌘→ previous/next, ⌘↑ ⌘↓ volume.
- **Palette**: a global hotkey opens a small palette; pick an action and it
  is sent to the V1, then the palette hides. The app you were in keeps focus
  (non-activating panel).

```
Mac: hotkey → palette → adb shell /usr/data/player/bin/player --ctl <cmd>
V1:  player --ctl  →  /tmp/v1ctl (FIFO)  →  running player  →  /tmp/v1ctl.state
```

The device side is `player/src/remote.c` (protocol in `remote.h`). The V1
needs a player built from this tree. A player older than `--ctl` does not
know it and starts a second player instead (seen 2026-12-14), and the
player window asks for `status` every second: push a current build
(player/README.md, "Run on the V1") before you open the app. Builds from
2026-12-16 on refuse to start beside a running player.

## Build and run

```sh
cd host/quickpick
swift test                       # V1Control: protocol, actions, matcher, adb args
swift run QuickPick -dryRun YES  # UI only, fake player, no adb
scripts/bundle.sh                # build/QuickPick.app, ad-hoc signed
open build/QuickPick.app
```

Needs Xcode or the Command Line Tools (Swift 5.9+), macOS 13+, and `adb`
(`brew install android-platform-tools`). The Carbon hotkey needs no
Accessibility or Input Monitoring permission.

## Use

- Default hotkey ⌃⌥⌘V. Type to filter (fuzzy; each word can hit the title
  or a keyword, e.g. `xf hi`), ↑/↓, Return or click, ⌘1…⌘9 for the first rows,
  Esc or click elsewhere to close.
- On open it asks the player for `status` and fills in play/pause, volume,
  current crossfeed/ReplayGain/EQ, and the card's AutoEQ profiles.
- A refusal (`card is on USB`, `USB DAC mode`, `player not running`) stays in
  the footer for a few seconds.

## When it does not work

The footer (palette) or the window says what failed:

- `adb not found`: `brew install android-platform-tools`, or set `adbPath`.
- `V1 not reachable over ADB: ... no devices`: cable, then `adb devices`
  should list `ingenic_2233`. Starting or stopping USB storage on the V1
  drops the ADB connection for a moment.
- `V1 not reachable over ADB: ... more than one device`: set
  `adbSerial ingenic_2233` (below).
- `player not installed on the V1`: push a build (player/README.md, "Run on
  the V1").
- `player not running` (or `no answer from the V1 in time`): the player is
  not up; `adb shell pidof player`, and see
  `/tmp/v1-player-launcher.log` on the V1.

## Settings

`defaults write io.github.thundercok.v1quickpick KEY VALUE` for the bundled
app, or `-KEY VALUE` after `swift run QuickPick`. Restart the app after a change.

| key        | default            | |
|------------|--------------------|-|
| hotkey     | `ctrl+opt+cmd+v`   | `cmd`/`opt`/`ctrl`/`shift` + letter, digit or `space`; one of cmd/opt/ctrl required |
| adbPath    | searched           | Homebrew, /usr/local, ~/Library/Android/sdk, ANDROID_HOME, PATH |
| adbSerial  | none               | `adb -s`; the V1 reports `ingenic_2233` |
| dryRun     | NO                 | fake player, no adb |
| hidePlayerAtLaunch | NO         | start with only the menu-bar item |

## Commands (`player --ctl`)

`toggle play pause next prev`, `vol + | - | N`, `eq off | N`,
`xf off|low|medium|high`, `rg off|track|album`, `screen on|off|toggle`,
`now`, `status`, `seek S`, `art`. Output: `ok` or `err REASON`, then the
state lines. The window needs a player with `seek`/`art` and the
`pos_ms`/`len_ms`/tag fields (player/README.md, 2026-12-14 (2)); with an older
player it still works, without a timeline or cover.
Exit codes: 0 ok, 2 usage, 3 player not running, 4 refused, 5 timeout.
