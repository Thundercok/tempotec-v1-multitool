# Working on this

- `make test` runs everything that needs no V1. CI runs the same on every push.
- The player's screens, drawn by its real code: `cd player && KEEP=1 sh tests/run_ui.sh`.
- Building for the V1: [docs/build.md](docs/build.md). The result must not ask for
  anything newer than glibc 2.22 (`make -C player elf-report OUT=build/player.v1`).
- [player/README.md](player/README.md) is the dated log: what the player does and what
  was seen on a V1. [docs/](docs) has the hardware, the firmware and the recovery notes.

## Rules

- **Say what was seen.** A finding on the device has a date and a method. A passing
  test is no proof that it works on a V1.
- **Never commit** vendor firmware, flash dumps, keys or personal data. They belong in
  `work/`, which git ignores.
- **Light first.** 64 MB of RAM and one slow core: measure before and after, and leave
  out what nobody needs.
- **Five keys.** Everything has to work without the touch screen. The volume keys are
  always the volume.

## Dangers on the device

- Do not write to the DAC chips with `csreg … w`. Reading is fine.
- Never read `/sys/power/wakeup_count` in a loop, and never run `fsck -y` on a mounted
  volume.
- Never let the card be mounted on the V1 and on a computer at once. The player's own
  USB storage takes care of it; `adbon`/`adboff` do not.
- `flash_erase` and `nandwrite` only on the partition named `ota` (see
  [docs/recovery.md](docs/recovery.md)).
- Start a new player with a restart. Two players at once fight over the sound.
