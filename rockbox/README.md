# Rockbox for the V1

Our changes to Rockbox, kept as patches over a pinned upstream commit. The
source itself lives in `work/rockbox` (gitignored). Everything under this
directory that patches Rockbox is GPLv2 or later, like Rockbox.

Design: `docs/superpowers/specs/2026-12-02-rockbox-v1-design.md`.
Plan: `docs/superpowers/plans/2026-12-02-rockbox-v1.md`.

| | |
|---|---|
| Upstream | https://github.com/Rockbox/rockbox (read-only mirror of git.rockbox.org) |
| Pinned commit | `bd3aa6088d37de29b13a7e9ef85e52a6a222fba3` (2026-12-01) |
| Toolchain | `mipsel-rockbox-linux-gnu`, gcc 9.5.0, glibc 2.27, alsa-lib 1.0.26, in the colima VM at `/opt/rockbox` |

```bash
git clone --depth 1 https://github.com/Rockbox/rockbox.git work/rockbox
rockbox/toolchain.sh                 # build the toolchain in the colima VM (30-60 min, once)
rockbox/check_glibc.sh <elf>         # fail if it needs glibc > 2.22 (the V1's)
```
