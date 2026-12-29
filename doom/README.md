# Doom on the V1

A small port of [doomgeneric](https://github.com/ozkl/doomgeneric): its own program, started
by Deck > Doom. GPL-2.0 (`COPYING`), unlike the rest of this repository. Neither Doom's source
nor its game file is in git.

```sh
sh doom/fetch.sh --wad                 # the source, and shareware Doom from Debian, both checked
make -C doom check host && sh doom/tests/run_host.sh
docker run --rm --init -v "$PWD":/repo -v ~/x-tools:/work -w /repo/doom \
  -e PATH=/work/v1/bin:/usr/bin:/bin v1-toolchain make device CC=mipsel-linux-gnu-gcc
```

Install: `doom/build/doom.v1` as `/usr/data/player/bin/doom` (chmod 755), `doom1.wad` into the
folder `doom` on the card.

| Control | In the game | In a menu |
|---|---|---|
| Thumb, anywhere | walk and turn, far: run | |
| Prev | fire | back |
| Play | open, use | choose, yes |
| Vol + / - | another weapon | up / down |
| Next | the menu | close, no |
| Back | screen off and on | |
| Back held 1 s | out | |

The volume is the player's at the start; in the game, use Doom's own menu. No music, only
effects. Saves are in `/usr/data/player/doom/.savegame`, named after the level.
