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
| Sysroot dynamic loader | `ld-2.27.so` (glibc 2.27) |
| ALSA development files | Headers and shared libraries present; version not yet established |

Compiler path observed:
`/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc`.

The compiler is configured with the sysroot above. The sysroot contains
`libc.so.6`, `ld-2.27.so`, ALSA headers, and `libasound.so.2`. The loader
name establishes that this sysroot is built around glibc 2.27, newer than
the V1's reported glibc 2.22.

**Do not deploy a binary linked against this sysroot to the V1 yet.** A
successful link does not make a binary compatible with an older target
userspace. We still need the actual ELF version requirements and a compatible
build sysroot/toolchain.

The Colima VM's Ubuntu version is the host environment, not the target
userspace version.

## Source and build commands

From the repository root:

```sh
# Host tests (requires a C compiler, ffmpeg and lame for decoder fixtures, python3 with Pillow for UI screenshots)
make -C player clean
make -C player test

# Device build with the glibc 2.22 toolchain (see "glibc 2.22 toolchain")
cd player
make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1
make elf-report OUT=build/player.v1
make boot CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc   # build/v1-boot.v1, needed by firmware/make-image.sh
$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc -Os -Wall -Wextra -std=gnu99 -s \
    -o build/v1-find.v1 ../firmware/sync/v1-find.c
# copy build/v1-find.v1 beside player.v1; make-image looks for it there
```

The device target compiles the sources listed in `player/Makefile` with
`PLAYER_DEVICE` and `PLAYER_ALSA`, and links ALSA, pthreads, and libm.
The build defines `_FILE_OFFSET_BITS=64`, required for files larger than
2 GiB on the 32-bit target.

The Makefile's default compiler is the host `cc`. Always pass the cross
compiler explicitly for a V1 binary. GitHub Actions host checks are not a
device build: CI does not produce `player.v1` and does not run
`elf-report` on it.

## Cross-toolchain notes

The legacy Rockbox toolchain bootstrap is `archive/rockbox/toolchain.sh`.
It builds `mipsel-rockbox-linux-gnu-gcc` 9.5.0 with glibc 2.27 and ALSA
1.0.26 inside Colima, installing under `/opt/rockbox`.

That script belongs to the archived Rockbox workflow and requires an
untracked Rockbox source checkout at `work/rockbox`. It is not, by itself,
a clean bootstrap for the standalone player. The installed compiler and
sysroot have been located, but their exact build configuration and library
provenance still need to be recorded.

The current sysroot's glibc 2.27 is newer than the V1's glibc 2.22. Do not
infer compatibility from the compiler name or successful linking. Inspect
the resulting ELF's required symbol versions, but treat any binary linked
against this sysroot as unsuitable for deployment until a compatible build
environment has been established. The archived
`archive/rockbox/check_glibc.sh` checks a binary against GLIBC_2.22 using
`readelf`; it does not make an incompatible sysroot safe.

## glibc 2.22 toolchain

Added 2026-12-14. `player/tools/toolchain/` builds a cross toolchain whose
sysroot holds glibc 2.22, the V1's version, so a device build links against
the same symbol versions the V1 has:

```sh
cd player
sh tools/toolchain/fetch_sources.sh ~/v1-src          # git, ~2 GB on disk
sh tools/toolchain/build_v1_toolchain.sh ~/v1-src ~/x-tools/v1
make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1
make elf-report OUT=build/player.v1
```

On the Mac (Colima/Docker), use the wrappers instead; they run the same
scripts in an Ubuntu 24.04 container, with `X` (default `~/x-tools`) as the
work folder:

```sh
sh player/tools/toolchain/docker_build.sh              # toolchain -> $X/v1
sh player/tools/toolchain/docker_make.sh device elf-report   # player.v1
```

The toolchain's binaries are Linux with `/work/v1` baked in, so run them only
through `docker_make.sh`.

Host packages (Ubuntu 24.04): `build-essential gawk bison flex texinfo m4
autoconf automake libtool libgmp-dev libmpfr-dev libmpc-dev
binutils-mipsel-linux-gnu git`.

| Part | Version | Source |
|---|---|---|
| gcc | 9.5.0 (C only) | `gcc-mirror/gcc` tag `releases/gcc-9.5.0` |
| glibc | 2.22, `--enable-kernel=3.2` | `bminor/glibc` tag `glibc-2.22` |
| Linux headers | 4.4.94 (the V1's kernel) | `gregkh/linux` tag `v4.4.94` |
| alsa-lib | 1.0.26 (as the Rockbox sysroot) | `alsa-project/alsa-lib` tag `v1.0.26` |
| binutils | 2.26 | built from the release tarball (glibc 2.22's ld.so does not link with 2.42); Ubuntu's `binutils-mipsel-linux-gnu` is only the bootstrap |

ABI: o32, hard-float, FP32, `-march=mips32r2`. Reason: the Rockbox toolchain
(`rockboxdev.sh` target `y`) passes no float or arch option, so it is a
default hard-float `mipsel-linux-gnu` gcc, and player builds from it ran on
the V1 on 2026-12-09/10. glibc 2.21 and later refuse to load objects whose
FP ABI does not match, so a soft-float build would most likely not start.
The X1600 has an FPU: `/proc/cpuinfo` reports `Xburst V0.0  FPU V0.0`
(`reports/evidence/cpuinfo.txt`), so hard-float code runs on it directly.

Two fixes the old sources need with newer tools:
`glibc-2.22-fixes.patch` (libpthread's vfork alias, rejected by binutils
2.29 and later) and `-fgnu89-inline` for alsa-lib 1.0.26. glibc is built
without its manual (texinfo 7 crashes on it).

Seen on 2026-12-14 in a cloud x86_64 Ubuntu 24.04 container (not the
Colima VM), with this repository at `b7b45f8`:

- `build_v1_toolchain.sh` from an empty prefix: rc 0, 670 s on 4 cores.
- `make device` with this toolchain: rc 0.
- `make elf-report`: `ELF32 little endian, MIPS R3000, flags 0x70001007,
  noreorder, pic, cpic, o32, mips32r2`, interpreter `/lib/ld.so.1`, needed
  `libasound.so.2 libpthread.so.0 libm.so.6 libc.so.6`, glibc versions
  `2.0 2.2 2.3 2.3.2 2.7 2.17`, ALSA `ALSA_0.9`, "ok: nothing newer than
  GLIBC_2.22", rc 0. `readelf -A`: FP ABI hard float (double precision).
- The unit tests in `make check`, built with this toolchain and run under
  `qemu-mipsel` with the sysroot's `ld-2.22.so` and `libc-2.22.so`: all pass.

Seen on 2026-12-14 on the owner's Mac, in the Colima VM (Ubuntu 24.04 aarch64):

- `build_v1_toolchain.sh`: completed; `mipsel-linux-gnu-gcc (GCC) 9.5.0`.
- `make device`: rc 0. `player.v1` SHA-256
  `5f9b08d4ced2c691f95ecc14e5abdf9e2388945c27ef4b65b07413ab85d43af3`.
  `make elf-report`: same flags, interpreter, needed libraries and glibc
  versions as above, "ok: nothing newer than GLIBC_2.22".
- `readelf -A` on the V1's own `/lib/libc-2.22.so`: ISA MIPS32r2,
  FP ABI hard float (double precision). The toolchain's ABI matches.
- On the V1, after `adb reboot`: one `player` process running this binary;
  `player --ctl status` gives `ok=1`; music plays (owner, by ear).
- Every V1 run prints `/usr/lib/libasound.so.2: no version information
  available`: the V1's libasound has no symbol versions, the binary asks
  for `ALSA_0.9`. Playback works regardless.

Still unknown: the V1's own `libasound` version.

## Verify the toolchain and binary

Inside the Colima VM. For the glibc 2.22 toolchain use
`CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc`; the line below is the old
Rockbox toolchain (glibc 2.27, not for V1 binaries):

```sh
CC=/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc
SYSROOT=$($CC -print-sysroot)

$CC --version | head -1
$CC -dumpmachine
$CC -print-sysroot
$CC -print-search-dirs
ls -l "$SYSROOT/lib/ld-"* "$SYSROOT/lib/libc.so.6"
```

To investigate library versions and the compiler's actual link inputs:

```sh
find "$SYSROOT" -maxdepth 5 \\
  \\( -name "libc.so*" -o -name "libasound.so*" \\
     -o -name "asoundlib.h" -o -name "ld-*.so*" \\) \\
  -print | sort
```

For a built device binary:

```sh
file player/build/player.v1
sha256sum player/build/player.v1
readelf -h player/build/player.v1
readelf -l player/build/player.v1
readelf -V -W player/build/player.v1
```

Or, in one step (added 2026-12-13; needs binutils in the VM):

```sh
cd player
make elf-report OUT=build/player.v1
```

It prints the sha256, class, machine, interpreter, needed libraries and the
GLIBC and ALSA symbol versions, and exits 1 if anything needs a glibc newer
than 2.22 (`MAX_GLIBC` changes the limit), 3 if the file is not 32-bit
little-endian MIPS. Host test: `tests/run_elf.sh`. Run on the 2026-12-14
device build (`5f9b08d4…`, see "What is not yet reproducible" below).

Check the ELF interpreter and required GLIBC symbol versions. The maximum
allowed version for this device is GLIBC_2.22. An ELF check is necessary,
but the preferred fix is to build against a sysroot compatible with the
device rather than relying on accidental symbol compatibility.

## Deployment

The player binary lives on internal flash, not in the firmware image. The
current launcher starts `/usr/data/player/bin/player`; a player-only update
does not require rebuilding or flashing a `.upt` image.

After building, keep the old binary and copy the new one over ADB; the
reboot starts it (no need to stop the running player first):

```sh
adb shell 'cp /usr/data/player/bin/player /usr/data/player/bin/player.bak'
adb push player/build/player.v1 /usr/data/player/bin/player
adb shell 'chmod 755 /usr/data/player/bin/player'
adb reboot
```

To go back: `adb shell 'cp /usr/data/player/bin/player.bak
/usr/data/player/bin/player'` and `adb reboot`. The launcher logs why a
player did not start to `/tmp/v1-player-launcher.log`.

`start-stop-daemon -S -b -x /usr/data/player/start.sh` while a player runs
starts a second player (seen 2026-12-14); reboot instead and check
`adb shell pidof player` shows one pid.

The exact stop/restart sequence must be checked against the running process
before use. The device's vendor launcher and audio DMA allocation have
constraints: restarting the vendor player without a reboot has previously
caused static audio. Follow the warnings in [recovery.md](recovery.md) and
[CONTRIBUTING.md](../CONTRIBUTING.md); do not improvise a process restart.

For firmware or launcher changes, use the separate recovery and flashing
procedure in [recovery.md](recovery.md). Never substitute a player binary
update for a firmware update, or vice versa.

## What is not yet reproducible from the repository alone

- ~~A compatible glibc 2.22 target sysroot and its provenance.~~ Built by
  `player/tools/toolchain/` (2026-12-14), see "glibc 2.22 toolchain".
- The ALSA library version on the V1 itself.
- Exact compiler build configuration and provenance of the Rockbox toolchain
  in the Colima VM (no longer needed for player builds).
- ~~A run of the glibc 2.22 toolchain build inside the Colima VM
  (aarch64).~~ Done 2026-12-14, see "glibc 2.22 toolchain".
- ~~A recorded ELF report and SHA-256 for the player binary on the V1.~~
  Recorded 2026-12-14 for the binary pushed that day (`5f9b08d4…`).

These are open evidence gaps, not assumed facts. Capture them before calling
the build fully reproducible.
