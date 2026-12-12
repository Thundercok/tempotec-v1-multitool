# Player build and deployment

This document records the build path that is actually present in the
repository. It distinguishes observed environment details from items that
still need to be captured. A successful host test is not proof that a device
binary is ABI-compatible with the V1.

## Target

The V1 reports Linux 4.4.94, MIPS32r2 o32, and glibc 2.22. The player uses
ALSA on-device and host-side stubs for tests. A target binary must not require
glibc symbols newer than 2.22.

## Observed build environment

Captured from the development Mac on 2026-12-12:

| Component | Observed value |
|---|---|
| macOS | 26.5.2 (build 25F84) |
| Colima | 0.10.1 |
| Colima runtime | Docker |
| Docker client / server | 29.5.2 / 29.2.1 |
| Colima VM | Ubuntu 24.04.4 LTS (Noble) |
| VM kernel / architecture | Linux 6.8.0-100-generic / aarch64 |
| VM resources | 4 CPUs, 4 GiB RAM, 100 GiB disk |
| Cross-compiler | GCC 9.5.0 |
| Compiler target | `mipsel-rockbox-linux-gnu` |
| Compiler sysroot | `/opt/rockbox/mipsel-rockbox-linux-gnu/sysroot` |

Compiler path observed:
`/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc`.

These facts identify the current VM and compiler, but do not establish the
provenance or ABI compatibility of the sysroot and libraries. In particular,
the VM's Ubuntu version is not the target userspace version.

## Source and build commands

From the repository root:

```sh
# Host tests (requires a C compiler, ffmpeg and lame for decoder fixtures)
make -C player clean
make -C player test

# Device build, from the Colima Linux VM where the cross-compiler is installed
cd player
make device CC=mipsel-rockbox-linux-gnu-gcc OUT=build/player.v1
```

The device target compiles the sources listed in `player/Makefile` with
`PLAYER_DEVICE` and `PLAYER_ALSA`, and links ALSA, pthreads, and libm.
The build defines `_FILE_OFFSET_BITS=64`, required for files larger than
2 GiB on the 32-bit target.

The Makefile's default compiler is the host `cc`. Always pass the cross
compiler explicitly for a V1 binary. GitHub Actions host checks are not a
device build.

## Cross-toolchain notes

The legacy Rockbox toolchain bootstrap is `archive/rockbox/toolchain.sh`.
It builds `mipsel-rockbox-linux-gnu-gcc` 9.5.0 with glibc 2.27 and ALSA
1.0.26 inside Colima, installing under `/opt/rockbox`.

That script belongs to the archived Rockbox workflow and requires an
untracked Rockbox source checkout at `work/rockbox`. It is not, by itself,
a clean bootstrap for the standalone player. The installed compiler and
sysroot have now been located, but their exact build configuration and
contents still need to be recorded.

**Important ABI check:** the V1 has glibc 2.22, while the legacy toolchain
notes glibc 2.27. Do not infer compatibility from the compiler name or
successful linking. Inspect the resulting ELF's required symbol versions
before deploying it. The archived
`archive/rockbox/check_glibc.sh` checks a binary against GLIBC_2.22 using
`readelf`; it can be reused if the toolchain environment is available.

## Verify the toolchain and binary

Inside the Colima VM:

```sh
/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc --version | head -1
/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc -dumpmachine
/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc -print-sysroot
/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc -print-search-dirs
```

For a built device binary:

```sh
file player/build/player.v1
sha256sum player/build/player.v1
readelf -h player/build/player.v1
readelf -l player/build/player.v1
readelf -V -W player/build/player.v1
```

Check the ELF interpreter and required GLIBC symbol versions. The maximum
allowed version for this device is GLIBC_2.22. Do not copy a binary that
requires a newer version to the player.

## Deployment

The player binary lives on internal flash, not in the firmware image. The
current launcher starts `/usr/data/player/bin/player`; a player-only update
does not require rebuilding or flashing a `.upt` image.

After building, stop the currently running player safely, then copy the
binary over ADB:

```sh
adb push player/build/player.v1 /usr/data/player/bin/player
adb shell 'chmod 755 /usr/data/player/bin/player'
adb shell 'start-stop-daemon -S -b -x /usr/data/player/start.sh'
```

The exact stop/restart sequence must be checked against the running process
before use. The device's vendor launcher and audio DMA allocation have
constraints: restarting the vendor player without a reboot has previously
caused static audio. Follow the warnings in [recovery.md](recovery.md) and
[HANDOFF.md](../HANDOFF.md); do not improvise a process restart.

For firmware or launcher changes, use the separate recovery and flashing
procedure in [recovery.md](recovery.md). Never substitute a player binary
update for a firmware update, or vice versa.

## What is not yet reproducible from the repository alone

- Exact compiler build configuration and provenance of the installed
  cross-toolchain.
- Sysroot contents, including the actual glibc headers/runtime and ALSA
  headers and libraries used for the current player binary.
- A clean toolchain bootstrap independent of the archived Rockbox checkout.
- A recorded ELF report and SHA-256 for the currently flashed player binary.

These are open evidence gaps, not assumed facts. Capture them before calling
the build fully reproducible.
