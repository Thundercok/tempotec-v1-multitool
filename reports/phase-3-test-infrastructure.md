# Phase 3: Test infrastructure and reproducible builds (2026-12-18)

Nothing committed, pushed or deployed. The V1 was not touched in this phase.
Logs: `reports/evidence/phase3/`.

## A. Baseline (before changes)

| Suite | Command | Result |
|:---|:---|:---|
| player | `make -C player test` | exit 0, 916 PASS, 0 FAIL |
| link | `make -C link test` | exit 0 |
| fetch | `make -C fetch test` | exit 0 |

Old CI (`ci.yml`) ran: `bun run lint`, `bun run build`, `make -C player check`, `make -C link test`, `make -C fetch test`.

Gaps found:

| Gap | Effect |
|:---|:---|
| CI ran `check`, not `test` | `run_decode.sh`, `run_tags.sh`, `run_ui.sh` and `check-elf` never ran in CI |
| No ffmpeg or lame installed in CI | those scripts could not have run there anyway |
| `check-bt-dac` in neither `check` nor `test` | the bt-dac script test never ran automatically |
| `check`, `test`, `clean` each held a hand-copied list of 25 tests | list drift; `test_cast` and `test_sysinfo` were missing from `.gitignore` and showed as untracked binaries |
| No root-level `make test` | contributors needed three separate commands |
| No dependency check | a missing ffmpeg gave an obscure shell error |

## B. Changes (uncommitted)

| File | Change | Why |
|:---|:---|:---|
| `player/Makefile` | one `UNIT_TESTS` list drives `check`, `test`, `clean` | removes the drift |
| `player/Makefile` | `check` runs units in a `set -e` loop | first failure stops with a non-zero exit |
| `player/Makefile` | `test` = `check-deps` + `check` + decode, tags, UI, ELF tool, bt-dac | one command runs every deterministic host check |
| `player/Makefile` | new `check-lists` | fails if a `tests/test_*.c` is not in the list or in `.gitignore` |
| `player/Makefile` | new `check-deps` | clear error if ffmpeg, lame or python3 is missing |
| `player/.gitignore` | added `tests/test_cast`, `tests/test_sysinfo` | stray binaries |
| `Makefile` (new, root) | `test` = player + link + fetch; `check`; `clean` | one canonical command |
| `.github/workflows/ci.yml` | installs build tools, ffmpeg, lame; runs `make test`; `permissions: contents: read`; 20 min timeout | CI now runs the canonical suite |

No application source and no test assertion was changed or removed.

## C. Test coverage (local, after changes)

`make clean && make test` from the repo root: exit 0, 945 PASS, 0 FAIL.
The rise from 916 is the bt-dac script test (29 checks), now inside `test`.

| Group | Runs in `make test` | Needs |
|:---|:---|:---|
| 24 host unit tests (EQ, autoeq, crossfeed, tempo, bookmark, serial, smartpl, vis, lyrics, jpeg, playlist, drivers, modem, cue, toolbox, netdiag, sysinfo, remote, usbplug, btdac, ducky, hidkbd, cast) | yes | cc |
| Decoder fixtures (FLAC, MP3, WAV, AIFF; 16/24-bit, float) | yes | ffmpeg, lame |
| Tag fixtures (ID3v1/v2, Vorbis, ReplayGain, Vietnamese text) | yes | ffmpeg, lame |
| UI render (screens to PNG, card-tree fixtures) | yes | ffmpeg, lame, python3 |
| ELF tool check (`elf_report.sh` limits) | yes | readelf, or Docker on macOS |
| bt-dac script against stub tools | yes | `/proc`, or Docker on macOS; about 40 s |
| `link` protocol tests | yes | cc |
| `fetch` Python tests | yes | python3 |
| Web type-check and build | CI only (`bun run lint`, `bun run build`) | bun |

## D. CI results

- **Local:** success, see C.
- **GitHub Actions:** **not run on the new workflow.** The last run (`#50338965129`, commit `8349b00`) used the old `ci.yml`.
- **Unverified in CI:** the apt package set, and `check-bt-dac` and `check-elf` on the Ubuntu runner (both ran only via Docker on macOS here).
- **Needs authorization:** pushing, which is needed to see the first real result.

## E. Build reproducibility

| Item | Value |
|:---|:---|
| Toolchain | `~/x-tools/v1`: GCC 9.5.0, binutils 2.26, glibc 2.22, alsa-lib 1.0.26, built by `~/x-tools/build-v1-toolchain.sh` |
| Runs in | Docker image `v1-toolchain` (Ubuntu 24.04 plus make and libmpc3), `~/x-tools` mounted at `/work` |
| Command | `make CC=mipsel-linux-gnu-gcc OUT=<path> device` in `player/` |
| Build 1 and 2 | both 4073504 B, md5 `013f7ce8e4b0b7fec948988399d9e5a6`; `cmp` says **IDENTICAL** |
| Earlier build of the same commit | same md5 (before any change in this phase) |

The ELF report passes: ELF32 little-endian MIPS32r2 o32, interpreter `/lib/ld.so.1`, needs `libasound`, `libpthread`, `libm`, `libc`, GLIBC symbols up to 2.17, ALSA_0.9, "nothing newer than GLIBC_2.22".

Limits:
- Both builds used the same container and the same source path (`/tmp/p`). A different path or toolchain build was not tested.
- The toolchain itself is built from a script that downloads sources; its output was not rebuilt or compared.
- The device binary built from HEAD still does not match what is on the V1 (see `PHASE1_BASELINE.md`): the V1 now runs this HEAD build, installed earlier.

## F. Regression protection now automatic

- A new `tests/test_*.c` missing from the list or `.gitignore` fails `make check`.
- A failing unit test fails `make check` (confirmed with a mutated test in a scratch copy: exit 2, `Error 7`).
- A missing ffmpeg, lame or python3 stops `make test` with a clear message (confirmed).
- CI now covers decoder, tag, UI, ELF-tool and bt-dac checks that it skipped before.
- Binary ABI limits (`elf_report.sh`) are tested on a host file both ways, and the device binary passes the real check.

## G. Remaining gaps

| Gap | Why |
|:---|:---|
| Physical V1 behavior (audio output, display, touch, keys, Wi-Fi, Bluetooth, USB roles) | needs the device; no `test-hardware` target exists yet |
| Cross-compile and glibc 2.22 ELF check in CI | needs the custom toolchain image; CI only compiles for the host |
| Flicker, long-session stability | manual |
| Timing-based INFO lines (ns/frame, ms) | printed only, never asserted |
| `check-bt-dac` uses real sleeps (~40 s) | not flaky so far, slow |
| Third-party actions pinned by tag (`@v4`, `@v2`), not SHA | no repo convention found |
| ui.c warning (`-Wformat-truncation`, `eq_name` 64 bytes) on the cross build | not a test failure; not fixed (source untouched) |

## H. Recommendation

Push these changes on a branch and read the first real CI run. Then fix whatever fails on Ubuntu (most likely `check-elf` or `check-bt-dac` paths), before adding a cross-compile job.
