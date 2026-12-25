# v1breach

The Mac's side of **Breach** ([docs/breach.md](../../docs/breach.md)): it tells the V1 what
runs on this Mac, does what the V1 asks once its puzzle is won, and shows the takeover.

It is for the owner's own Mac, over the USB cable. It runs in a terminal, only while you
want it: no login item, no background service, nothing installed on the V1.

macOS 13 or later, Swift 5.9 or later, and `adb` for the real link.

## Build, run, stop

```bash
cd host/v1breach && swift build -c release
```

```bash
.build/release/v1breach
```

Open Profiler on the V1; until then it tries again every 2 s. Ctrl-C ends it: the
takeover goes, the screen's light comes back, no `adb shell` stays behind.

| Option | |
|---|---|
| `--serial S`, `--adb PATH` | another V1 than `ingenic_2233`, another adb |
| `--stdio` | the same lines on stdin and stdout, without a V1. **The actions are still real** |
| `--pretend` | a made-up Mac: every action and picture is only written down. Good with `--stdio` |
| `--facts` | print what the V1 would be told, and end |
| `--pictures DIR` (`--sample`) | the takeover as PNG files, of this Mac (or the made-up one) |
| `--home`, `--no-home` | look for TVs and speakers, or never |
| `--allow-keys` | ask macOS for the permission play, next and previous need |

To try the V1's side without a V1 and without touching the Mac:

```bash
(sleep 1; printf 'breach start\nbreach won\ndo volume 30\nshow start\n'; sleep 3; echo show end) | .build/release/v1breach --stdio --pretend
```

## What the V1 can do

Only what is in `Actions.table` (`Sources/BreachCore/Actions.swift`), and only while the gate is
open. A new action is one entry there. What this Mac cannot do is not on the list.

- **Sound**: volume, mute, output, speak one of six built-in sentences, play a sound.
- **Music**: play or pause, next, previous.
- **Programs**: bring one to the front, hide the others. None is ever closed.
- **Screen**: light, keep awake, sleep, lock.
- **TVs and speakers at home** (UPnP MediaRenderer, up to three): play, pause, stop, volume, mute.

Good to know:

- **Screen light.** Apple Silicon has no public call for the panel's light, so the picture is
  dimmed instead, never under 15 %. It comes back when the V1 goes quiet or v1breach ends.
- **Lock.** macOS has no public call for it. v1breach looks one up by name
  (`SACLockScreenImmediate`); if a macOS update drops it, the action is just not there.
- After **lock** or **sleep** you need your password as always. The V1 cannot unlock.

## Permissions

v1breach never makes macOS ask by itself.

| For | Permission | How |
|---|---|---|
| play, next, previous | Accessibility, for the program you start v1breach from | `v1breach --allow-keys` once, then start it again |
| TVs and speakers | Local Network | none from Terminal or over SSH; elsewhere `--home`, and macOS may ask |
| the rest | none | |

Accessibility is a wide permission, and all that runs in that terminal gets it. Without it only
those three are missing.

## The takeover

Six pictures over every screen; Play on the V1 goes to the next. All of it is read from this Mac.
The last one says it was the V1 and that nothing was changed. Nothing blinks or moves by
itself; with Reduce Motion each picture is there at once.

It ends with Esc, a click, Cmd-Tab, Back on the V1, the cable out, 6 s of silence, a change of
screens, or after 90 s. If the program itself hangs, a watchdog ends it at 95 s.

## What is said about this Mac

The keys in docs/breach.md and nothing else. Your name, the Mac's own name, addresses, window
titles and files are never sent: names of programs and sound outputs that hold them are left out or
replaced. Nothing is stored. Check it with `v1breach --facts`.

## Tests

```bash
swift test
```

They use a made-up Mac, a shell script in adb's place, and a made-up TV on 127.0.0.1. They read
this Mac's facts, and change nothing on it.

**Not tested yet**, since it needs the V1 or would disturb whoever sits at the Mac:

- a real V1 over the real `adb`, and what stays there if v1breach is killed with `kill -9`;
- the real actions (volume, lock, sleep, dimming, speech, media keys, ...);
- the real windows: Esc, Cmd-Tab, several screens, a program in full screen;
- a real TV or speaker, and macOS's Local Network question.

## Code

- `BreachCore`: lines, session, actions, UPnP, the adb link. No AppKit.
- `BreachScene`: draws the takeover into plain pixels.
- `BreachMac`: the real Mac: facts, actions, windows.
- `FontData.swift` is made by `scripts/gen_font.py` from the player's own font
  (Galmuri, SIL Open Font License 1.1).
