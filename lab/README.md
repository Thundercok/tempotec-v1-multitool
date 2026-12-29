# Live lab

Write a small C program on the Mac, save it, and it runs on the V1.

1. On the V1: Deck > Live lab. Cable to the Mac.
2. `sh lab/live.sh lab/examples/balls.c`
3. Change the file and save. Ctrl-C ends the Mac's side.

`v1lab.h` has the keys, the finger, tones and the clock; `player/src/gfx.h` the drawing, on
240 x 320. What the program prints comes back to the Mac and stands on the V1's page.
Hold Back on the V1 to end a program. It needs the toolchain of `docs/build.md` in
`~/x-tools/v1`, and a Docker image `v1-toolchain`: Ubuntu 24.04 with libmpc3, libmpfr6, libgmp10
and zlib1g.
A program runs as root: run only what you wrote or have read.
