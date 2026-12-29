# Doom on the V1: design

Status (2026-12-29): **built and tried on the V1 from memory, not installed.** What differs
from this design: it starts from Deck > Doom, the picture is drawn from Doom's 8-bit
screen, and a thread of its own sends it to the panel. Build and install: `doom/README.md`.

| Measured on the V1, 2026-12-29 | |
|---|---|
| Pictures | 58 a second, the panel's own limit; 35 steps of the game a second |
| CPU, memory | 22%, 5.4 MB |
| Sound | 0 breaks in 40 s; not listened to |
| Keys, touch, screen off and on, leaving | work, pressed by a script |

Open: which edge the keys are on (`-rot`), how it feels with a real thumb, 30 minutes of play.

## Goal

Shareware Doom, started from **Tools > Doom**, playable with one thumb on the
screen and the V1's own keys. For fun: it is a side project, outside player 2.0
(`overhaul-v2.md` lists games as not in 2.0).

| In | Out, for now |
|---|---|
| Episode 1, sound effects, 6 save slots | Doom's music (needs a synthesiser) |
| Touch inside Doom | Touch in the player |
| Wired headphones | Bluetooth sound |
| The shareware game file only | Other WADs, mods, multiplayer |

**It has failed if** it makes the player worse: a crash that takes the player
down, a sudden loud sound, or keys pressed in Doom acting in the player.

## What it runs on

| Item | Fact | Source |
|---|---|---|
| Screen | 240x320, RGB565, two pages in `/dev/fb0` | `hardware.md` |
| Picture | Doom draws 320x200. Held sideways and stretched to 320x240 it fills the panel | arithmetic |
| CPU | 1 core, BogoMIPS 1001, FPU | `reports/evidence/cpuinfo.txt` |
| RAM | 27 MB available on 2026-12-02 with the stock player. Doom's own heap is 6 MiB | `hardware.md`, `i_system.c` |
| Space | `/usr/data` 10.4 MB free, card 94.7 GB free (older reading) | `reports/evidence/storage.txt` |
| Four of the keys | Play, Next, Vol+, Vol- share one ADC line: **one at a time** | `keyboard_adc.sh` |
| Prev, Power | Own GPIO lines: work together with any other key | `hardware.md` |
| Touch | One finger, `/dev/input/event1` (`hyn_ts`). **Tried on this V1 on 2026-12-07** under Rockbox | `archive/rockbox/docs/rockbox.md` |
| Touch quirks | A lift is an empty frame. A false touch at exactly (0,0) comes when the screen lights up and never lifts | same |

Speed in Doom is **not measured** yet.

## Controls

| Control | In the game | In a menu |
|---|---|---|
| Thumb drag, anywhere | Walk and turn; a long drag runs | Move, change sliders |
| Prev | Fire | Back |
| Play | Open, use | Select; "yes" to a question |
| Vol+ / Vol- | Next / previous weapon | Up / down |
| Next | Opens the menu | Closes it; "no" to a question |
| Power, short | Freezes the game, screen off. Again: back on | same |
| Power, held 1 s | Quits to the player. Unsaved progress is lost | same |

- The stick starts where the thumb lands: 12 px dead zone, running from 45 px.
- Doom wants a typed name for a save. An empty slot gets the level's name, such
  as `E1M3`.
- Frozen for 60 minutes: Doom quits, so the player's own power-off can work.
- The volume is the player's volume at the start. In the game, use Doom's own
  Sound Volume menu, because the volume keys change weapons.

## Approaches

| Way | Gives | Costs | |
|---|---|---|---|
| **A. `doomgeneric` as its own program, started by the player** | Small port (5 functions). A crash ends only Doom. GPL code stays out of the player | One more binary | **Picked** |
| B. Doom inside the player | One binary | A Doom error calls `exit()` and kills the player; the player becomes GPL-2.0 when shared | No |
| C. Rockbox's Doom plugin | Already written | Needs Rockbox, which is archived here | No |

Controls: keys only was the other choice. With one shared key line you could
not walk and turn at once.

## How it works

```
player: Tools > Doom
  checks  ->  saves position, stops music, closes the sound output
          ->  sets the DAC to the player's volume
          ->  starts /usr/data/player/bin/doom and waits
doom:     takes the keys and touch for itself (EVIOCGRAB), draws, plays
          ->  exits
player:   repaints, restores brightness, resets its idle clock
```

| What | Where | In git |
|---|---|---|
| Our port code, tests, scripts | `doom/` | yes, GPL-2.0 |
| `doomgeneric` source | `doom/build/`, fetched at commit `e257a09527062bfb986b6e5e0780839b6cbd5b71` | no |
| Program on the V1 | `/usr/data/player/bin/doom` | no |
| Game file | `<card>/doom/doom1.wad` | **never** |
| Saves | `/usr/data/player/doom/.savegame/` (internal flash, so a bad card cannot eat them) | no |
| Log | `/tmp/doom.log` | no |

## Safety rules

1. **Never start loud.** The DAC's boot value is full level (`audio.c`). The
   player sets its own volume before Doom starts. If that fails, Doom starts
   with no sound.
2. **Wired only.** With Bluetooth headphones or Bluetooth DAC on, Tools > Doom
   refuses and says why.
3. ALSA periods stay at 11 ms or longer (`overhaul-v2.md`, finding 10).
4. Newest glibc symbol: 2.22.

## Facts about `doomgeneric` that shape this

Read from its source, not built or run.

- It never reads or writes its settings file. Doom's volume and options go back
  to their defaults at each start. Accepted for the first version.
- Its sound hook wants a header from SDL. An empty stand-in header is enough,
  since we supply the sound code.
- The next/previous weapon keys exist but are unset. We set them at start.
- A key pressed and released within one game step (1/35 s) can be missed, so
  every press is held for at least 60 ms.

## The game file

`doom1.wad`, shareware: 4,196,020 bytes, MD5
`f0cefca49926d00903cf57551d901abe`, SHA-1
`5b2e249b9c5133ec987b3ea77596381dc0d6bc1d` (one source: Debian's
`game-data-packager`, `doom.yaml`).

From Debian's `doom-wad-shareware` 1.9.fixed-5 package. Its licence file says
the attached licence does not clearly allow redistribution, but includes a 1999
email from John Carmack calling the file freely distributable. So: download it
for this V1, never put it in this repo or in a firmware image.

## Open

| Question | Who | Effect |
|---|---|---|
| With the V1 upright, screen facing you, which edge are the keys on? | Owner | Which way the picture turns, so the keys land under the right hand. One constant |
| Is 35 fps reached? | Measured in the last task | If not: draw every second frame |
| Do the shared keys react fast enough? | Same | Fire is on Prev, which is not on that line |

## Done when

- It starts from Tools, and episode 1's first level can be finished.
- 35 game steps a second, at least 25 pictures a second.
- Doom's memory (RSS) is 12 MB or less.
- 30 minutes of play with no crash and no sound break.
- After quitting, and after a forced kill, the player works as before.
