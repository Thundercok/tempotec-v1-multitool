# QuickPick (macOS)

A global hotkey on the Mac opens a small palette; pick an action and it is
sent to the V1's player, then the palette hides. The app you were in keeps
focus (non-activating panel). No notifications.

```
Mac: hotkey → palette → adb shell /usr/data/player/bin/player --ctl <cmd>
V1:  player --ctl  →  /tmp/v1ctl (FIFO)  →  running player  →  /tmp/v1ctl.state
```

The device side is `player/src/remote.c` (protocol in `remote.h`). The V1
needs a player built from this tree; older players have no `--ctl`.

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

## Settings

`defaults write io.github.thundercok.v1quickpick KEY VALUE` for the bundled
app, or `-KEY VALUE` after `swift run QuickPick`. Restart the app after a change.

| key        | default            | |
|------------|--------------------|-|
| hotkey     | `ctrl+opt+cmd+v`   | `cmd`/`opt`/`ctrl`/`shift` + letter, digit or `space`; one of cmd/opt/ctrl required |
| adbPath    | searched           | Homebrew, /usr/local, ~/Library/Android/sdk, ANDROID_HOME, PATH |
| adbSerial  | none               | `adb -s`; the V1 reports `ingenic_2233` |
| dryRun     | NO                 | fake player, no adb |

## Commands (`player --ctl`)

`toggle play pause next prev`, `vol + | - | N`, `eq off | N`,
`xf off|low|medium|high`, `rg off|track|album`, `screen on|off|toggle`,
`now`, `status`. Output: `ok` or `err REASON`, then the state lines.
Exit codes: 0 ok, 2 usage, 3 player not running, 4 refused, 5 timeout.
