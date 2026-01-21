# What Rockbox already knows about HiBy OS players

Read on 2026-12-02 from the GitHub mirror `Rockbox/rockbox` (master, last
push 2026-12-01) with `gh api`, without cloning. We are writing our own player
and tool shell (C + LVGL, see roadmap Phase 4). This file records what
Rockbox's HiBy ports tell us about the V1, and what we can reuse.

## The HiBy R1 is close to a V1

| | HiBy R1 (Rockbox) | V1 (ours) | Source |
|---|---|---|---|
| SoC | Ingenic X1600E | X1600 (E unconfirmed) | `firmware/export/config/hibyr1native.h` |
| RAM | 64 MiB LPDDR2 | 64 MB | same |
| SD mount | `/data/mnt/sd_0` (`PIVOT_ROOT`) | `/usr/data/mnt/sd_0` | `config/hibyr1.h` |
| Firmware file | `.upt` with `ota_v0/xImage.*` and `rootfs.squashfs.*` | same layout | `tools/r1_patcher/r1_patcher.sh` |
| Screen | 480×800, RGB565 | 240×320, RGB565 | `config/hibyr1.h`, `/sys/class/graphics/fb0` |
| Buttons | keymap `HIBY_R3PROII_PAD`, plus touch | 6 keys, plus touch | `target/hosted/hiby/r1/button-r1.c` |

The R1 has two ports. One is *hosted*: Rockbox runs as a Linux program in
place of `hiby_player`. The other is *native* (bare metal, no Linux),
completed on 2026-09-09. Both are active in 2026. The hosted HiBy code is
shared by the R1, R3 Pro II and HiDiz AP80 Max (`target/hosted/hiby/`).

## Confirmed on the V1

**ALSA mixer controls match.** `amixer controls` on the V1 lists exactly the
controls that `target/hosted/hiby/hibylinux_codec.c` drives:

```
Left Playback Volume   Right Playback Volume   Mute Output   Soft Mute
Digital Filter         Output Port Switch      DOP_EN        NOS_EN   DRE_EN
```

So the V1's sound driver stack (`sa_sound_hbc3000`, `codec_cs43198_dual`)
offers the same mixer controls as the R1 family. We can drive volume,
mute and output routing the way Rockbox does.

## How Rockbox does it (to copy the approach, not the code)

- **Start-up.** `tools/hiby_patcher.pl` and `r1_patcher.sh` unpack the stock
  `.upt`, replace `/usr/bin/hiby_player.sh` with a launcher, and repack. The
  launcher kills `hiby_player` and runs the Rockbox binary, then reboots when
  it exits. This is what `tools/upt_pack.py` already does with patches, and it
  keeps `S50sys_server`, Wi-Fi and Bluetooth.
- **Audio.** `target/hosted/pcm-alsa.c` opens the PCM **once** at init. On a
  sample-rate change it calls `snd_pcm_drop` and sets the hardware parameters
  again, without closing the device. On the V1 that matters because
  `sa_hgl_dma` needs an 8 MiB contiguous buffer (docs/recovery.md). Still
  unconfirmed: whether that buffer is allocated at `open` or at `hw_params`.
  Test it with our own program before relying on rate changes.
- **Buttons.** `target/hosted/button-devinput.c` reads `/dev/input/event*`
  (evdev). The V1's keys arrive there as standard codes (docs/hardware.md).
- **Screen.** `target/hosted/lcd-linuxfb.c` draws straight into `/dev/fb0`
  with mmap.
- **USB.** `target/hosted/hiby/usb-hiby-gadget.c` drives the configfs gadget.
  Its commit "hibyr1: fix USB gadget UDC unbind (empty write is a no-op)"
  (2026-07-02) is the same behaviour we worked around in `v1-usbdisk`.

## Toolchain

Rockbox builds its own `mipsel-rockbox-linux-gnu` toolchain
(`tools/rockboxdev.sh`): binutils 2.38, gcc 9.5.0, Linux headers 3.10.108,
glibc 2.27 (`--enable-oldest-abi=2.16`), alsa-lib 1.0.26. The V1 has glibc
2.22, so a binary linked against 2.27 may need symbol versions the V1 lacks
(unconfirmed). For our own code we target glibc 2.22 directly with Zig.

## License

Rockbox is GPLv2 or later. Reading it to learn how the hardware behaves, and
using the same ALSA control names, is fine. Copying its code (for example
`pcm-alsa.c` or `alsa-controls.c`) makes our app GPLv2+. This repo has no
license yet, so decide before copying any code.

## HiBy baseline for the gate, 2026-12-02

Measured over ADB with `tools/v1_rockbox.sh measure` on firmware 1.3 with
`enable-adb`, `hiby_player` (comm `system_main_thr`) running since boot.
CPU is busybox `top`'s %CPU for the player, sampled once a second.

| State | RSS (peak) | Threads | CPU mean / max | MemAvailable |
|---|---|---|---|---|
| Idle in a menu, nothing playing (10 s) | 14.8 MB (16.3 MB) | 31 | 4.3 % / 6 % | 22.4 MB |
| Idle again, nothing playing (30 s, re-measured) | 12.7 MB (16.3 MB) | 31 | 1.9 % / 3 % | 22.3 MB |
| Playing a FLAC, no input (30 s) | 14.1 MB | 31 | 4.7 % / 7 % | 22.4 MB |
| Playing, scrolling a long list with Next (30 s) | 13.5 MB | 31 | 9.0 % / 80 % | 22.4 MB |

The first 10 s idle sample (4.3 %) likely caught leftover work; the 30 s
re-measure gives 1.9 %, so playing a FLAC adds roughly 3 points. Scrolling spikes to 80 % of a core. The V1's
kernel has no `/proc/asound`, so playback could not be confirmed from ALSA.
Rockbox passes the gate if it is below these with the same FLAC and the
same kind of scrolling, and all six keys work.
