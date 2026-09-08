# Breach: the V1 takes over the owner's Mac

Written 2026-12-26. The owner asked for three things in one, and wants depth,
not three small toys: **profile** the Mac, **break in** by a puzzle made from what
really runs on it, then **control** it, with a full-screen takeover as the finale.

Only for the owner's own Mac. It works because the owner starts `v1breach` on the
Mac and has allowed that Mac's ADB. It is a game with a real reward, not an attack.

## Who does what

| Part | Files | Job |
|---|---|---|
| Mac helper | `host/v1breach/` | tells the V1 about the Mac, does what it asks, shows the takeover |
| Puzzle | `player/src/breach.{c,h}`, `player/src/breach_ui.{c,h}`, `player/tests/test_breach.c`, `player/tests/render_breach.c` | the break-in, no knowledge of the link |
| Link and screens | `player/src/maclink.{c,h}`, `player/src/mac_ui.{c,h}`, `prof_ui.c`, `ui.c`, `Makefile`, `README.md`, `tests/render_ui.c` | the Mac on the Profiler map, its file, the control screen |

Nobody edits another part's files. A change to this page or to `breach_ui.h` is
agreed with the link part first.

## The way between them

The USB cable, through ADB. Checked on the V1 2026-12-26: `adb reverse` and
`adb exec-out` are refused by its adbd; `adb shell` carries lines both ways, but
through a terminal, so the helper sends `stty -echo` first and strips `\r`.

The player makes two FIFOs while Profiler is open: `/tmp/v1mac.in` (Mac to V1) and
`/tmp/v1mac.out` (V1 to Mac). The helper keeps one `adb shell` that copies its
stdin to the first and the second to its stdout. No FIFO: the player is not there,
try again every 2 s. Nothing is installed on the V1 for it.

One message is one line of UTF-8, at most 200 bytes with the `\n`, words separated by
one space; the last word of a message may hold spaces. Unknown messages are ignored.
Never sent: the user's name, host name, window titles, file names, addresses.

### Mac to V1

| Line | Meaning |
|---|---|
| `hello 1 SEED MODEL` | first line. SEED: 1 to 4294967295, new each time. MODEL: `MacBook Air`, never the name the owner gave it |
| `alive` | every 2 s when nothing else is said; 6 s of silence: gone |
| `fact KEY VALUE` | at the start and when it changed, at most once a second each. Keys: `os` `chip` `up` (seconds) `app` (name of the front app) `battery` (0-100) `power` (`cable` or `battery`) `cpu` (0-100) `mem` (0-100) `disk` (0-100) `vol` (0-100) `mute` (0/1) `out` (sound output) `net` (`wifi`, `cable`, `none`) `procs` (count) |
| `nodes N` then N times `node KIND PORT NAME` | what the puzzle is made of, 4 to 12. KIND `port`: a program that listens (PORT its number); `app`: a running app (PORT 0). NAME at most 23 bytes |
| `acts N` then N times `act ID KIND TITLE` | what it can do. ID: `[a-z0-9]`, at most 12. KIND: `tap`, `level` (0-100), `flip` (0/1), `pick` (a list) |
| `opts ID N` then N times `opt ID INDEX TITLE` | the list of a `pick` |
| `val ID VALUE` | where a `level`, `flip` or `pick` stands |
| `gate shut`, `gate open`, `gate wait SECONDS` | shut: `do` is refused until `won`. wait: after a loss |
| `did ID ok` or `did ID no REASON` | the answer to `do` |
| `show on`, `show off` | the takeover is on the screen, or is not |

### V1 to Mac

| Line | Meaning |
|---|---|
| `hi 1` | the player is here; the helper starts again from `hello` |
| `alive` | every 2 s; 6 s of silence: the helper ends the takeover and shuts the gate |
| `breach start`, `breach won`, `breach lost`, `breach quit` | the puzzle |
| `breach node K N NAME` | K of N nodes are taken, NAME the last one |
| `breach trace P` | how close it is to being found out, 0-100, when it changed by 5 |
| `do ID` or `do ID VALUE` | needs an open gate |
| `show start`, `show next`, `show end` | the takeover |

## Rules that hold for all parts

- **Calm pictures.** The owner got a headache from the moving Profiler. Nothing
  moves by itself, no flicker, no strobe, no blinking; a thing moves once, as the
  answer to a key or to real news. That goes for the Mac's screen too.
- **It always ends.** The takeover ends with Back on the V1, the cable out, 6 s of
  silence, Esc on the Mac, or after 90 s. It never holds the keyboard or the mouse,
  never touches a file, never needs a password.
- The helper has a fixed list of actions. No text from the V1 is ever run, opened or
  used as a path.
- Nothing starts by itself on the Mac: no login item, no background service.
- The V1's style is Paper: `ui_parts.h`, `ui_theme.h`. No new look.
- Five keys: Play, Next, Prev, volume up, volume down; Back is Power held.
