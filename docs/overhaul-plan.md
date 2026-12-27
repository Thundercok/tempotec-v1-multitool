# Plan: LAN scanner + Network toolkit (multitool), USB DAC mode (player)

> **Superseded (2026-12-27).** This plan was not built as written: none of
> `ui_core.h`, `lan_scan.c`, `net_ui.c`, `oui_data.c`, `palette.h`, `usbdac.c`
> or `v1-usbdac` exists, the player has more than one thread now, and its line
> numbers are old. The current plan is [overhaul-v2.md](overhaul-v2.md).

## Rule (owner 2026-12-11)
- **Build upon existing systems first — no bloated or speculative features.**
- Every change must extend existing player primitives (`ui.c` list/header/mini/toast, `wifi_ui.c` tick/action pattern, `v1-usbdisk` configfs gadget hook, `audio_open`/`audio_write`) inside hard V1 constraints.
- Hard constraints: Ingenic X1600E (MIPS32r2, hard-float), 240×320 RGB565, 64 MB RAM (~27 MB free, ~2.4 MB RSS baseline), glibc 2.22 (no `powf`), 5 physical keys only, single-thread tick loop, ≤17% scrolling CPU, read-only CS43131 I2C while kernel codec is active.

## Context
- Owner asked for an overhaul (2026-12-11); small features were rejected.
- Chosen: LAN device scanner, Network toolkit, USB DAC mode.
- Wi-Fi join works (`player/src/wifi_ui.c`, wpa_cli on wlan0).
- Player binary is pushed over ADB to `/usr/data/player/bin/player`; no reflash.
- Repo rule: scan only networks the owner owns or may test.

## Order of work
0. Split shared UI helpers out of `ui.c` only as far as new screens need (`draw_header`, `draw_list`, `draw_mini`, `show_toast` → `ui_core.h`). No full refactor.
1. LAN scanner (base for the toolkit).
2. Network toolkit.
3. USB DAC: spike on the V1 first, then build.

## 1. LAN device scanner
- `player/src/lan_scan.c/.h` (engine) + `player/src/net_ui.c/.h` (all network screens; API like `wifi_ui.h`: `open/action/tick/wait_ms/draw`).
- Subnet from `ioctl(SIOCGIFADDR/SIOCGIFNETMASK)` on wlan0; cap /24.
- Non-blocking, advanced from `tick`:
  - UDP packet to each host (port 9) → read `/proc/net/arp` for live MACs.
  - TCP connect probes (≤32 at once, 300 ms): 22, 53, 80, 443, 445, 554, 631, 5000, 8080, 9100, 62078.
- Names: mDNS reverse PTR (224.0.0.251:5353), then NetBIOS (UDP 137); else IP.
- Vendor: compact OUI table (~400 prefixes) in `player/src/oui_data.c`.
- Type guess from vendor + ports: router, phone, printer, TV, PC, camera.
- Screens: list (name/IP, vendor, type, gateway and V1 marked, scan progress); detail (IP, MAC, vendor, ports with service names, first/last seen, "Wake" action).

## 2. Network toolkit (same `net_ui.c`)
- Wake-on-LAN: magic packet (6×FF + 16×MAC) to subnet broadcast UDP 9; from scanner detail or a saved list (`/usr/data/player/wol`).
- Ping: raw ICMP socket (player runs as root), 1/s, live latency graph (60 points), loss %, min/avg/max; targets: gateway, 1.1.1.1, any scanned host.
- DNS lookup: own non-blocking UDP query to the resolver in `/etc/resolv.conf` (A record), shows answer + time; names typed with the existing letter strip from Search.
- New-device alert: Settings toggle; while Wi-Fi is joined, ARP sweep every 5 min; MAC not in `/usr/data/player/lan_known` → toast "New device: <vendor> <IP>". Known list grows from the first scan; device detail has "Forget".
- Entry (owner 2026-12-11): new **Tools** card on Home.
  - `draw_home` (`player/src/ui.c:3584`): keep the 2x2 cards, add a full-width 5th card at y=188 (224x40), label "Tools", sub-line = joined SSID or "Wi-Fi off".
  - `home_cursor` range 0..5; card 5 opens `MODE_TOOLS` (menu drawn by `net_ui.c`, not an `hgroups` entry, since `hgroup_t.tiles` holds max 4 tile ids).
  - Tools menu rows: LAN scan, Ping, DNS lookup, Wake-on-LAN, New-device alert (On/Off), Wi-Fi (opens existing `wifi_open()`). Network rows greyed with "Join Wi-Fi first" when not joined.
  - Back from a tool returns to the Tools menu; Back from the menu returns to Home on the Tools card.
  - Update `render_ui.c` screenshots and status names (`player/src/ui.c:2544`).

## 3. USB DAC mode
Facts: firmware ships `/usr/bin/uac_device_config.sh` (gadget function `uac_sa`, host→V1 stereo 16-bit 48 kHz, plus `hid.usb0` consumer-control) but it needs its own gadget and fails while ADB holds the UDC (`docs/recovery.md:98`). `firmware/tools/device/v1-usbdisk` already adds a function to ADB's `adb_demo` gadget at runtime.

- Spike on the V1 (ADB, read results, nothing flashed):
  - Add `functions/uac_sa.a` to `adb_demo`, link to `configs/c.1`, rebind UDC; check `/proc/asound/cards` for a gadget capture card and the Mac's Sound output list.
  - Try `c_srate` 44100 and 96000; try adding `hid.usb0` (→ `/dev/hidg0`).
  - Log results with dates in `docs/hardware.md`.
- `firmware/tools/device/v1-usbdac` (`on|off|status --detached`), modelled on `v1-usbdisk`; installed to `/usr/data/bin` by `firmware/tools/v1_disk.sh status` like v1-usbdisk.
- `player/src/usbdac.c/.h`: thread that opens the gadget ALSA capture PCM and writes to the DAC through `audio_open/audio_write` (`player/src/audio.h`, keeps the `Output Port Switch`=2 setup).
  - Clock drift: ring buffer (~80 ms); drop or repeat one frame when fill leaves 25–75 %.
  - Silence when host idle; reopen on xrun.
- UI (`MODE_USBDAC`, reuses the USB storage flow: `usb_begin`/`usb_tick`, `player/src/ui.c:2303`): save RESUME, `engine_halt`, `index_wait`, tool `on`; screen shows "Waiting for computer" / "Playing 48 kHz 16-bit", volume, small peak bar.
  - Vol keys = DAC volume. Play/Next/Prev send HID play/pause/next/prev to the host if `/dev/hidg0` exists.
  - Back = tool `off`, return to Home. Not allowed while USB storage is on.
- Entry: Settings page, row under "USB storage".

## 4. Monochrome look (owner 2026-12-11, after the three features)
- Palette is `#define`d twice today (`player/src/ui.c:35`, `player/src/wifi_ui.c:26`).
- Move it to one `player/src/palette.h`; colours become `uint32_t` variables set by a theme table.
- Mono palette: black background, white text, grey for muted/dim, selection = inverted bar (white bg, black text); no blue ribbons, no yellow/green (status by symbol instead of colour).
- Scope pending owner answer: Tools screens only, or the whole player with Settings > Theme (Reload / Mono).
- Old Mono theme commits for reference: `57dfc20`, `d6b915f`.
- Host test: render every screen in both palettes; no colour outside the mono set.

### Theme engine idea (owner asked 2026-12-11: many themes, no lag) — not approved yet
- Theme = data file (`/usr/data/player/themes/*.theme`): ~12 colours + style flags (header ribbon/flat/box, selection fill/outline/invert, font set, corners, accent pattern). Parsed once at switch.
- Static decor (ribbons, gradients, patterns) rendered once into a cached layer; each frame copies it, then draws text.
- Speed-ups that pay for themes:
  - `gfx_present` (`player/src/gfx.c:76`) converts and dithers all 76,800 pixels every frame; convert only changed rows/rects, skip dither for flat themes.
  - `v1_display.c` has a dirty-rect double buffer but nothing calls it; wire it in.
  - Redraw only the dirty area (progress bar, scrolling title) instead of `gfx_clear` + full screen.
  - `ribbon`/`slash` (`player/src/ui.c:3060`) use float per row; fixed-point or cached.
- Rules for themes: no per-pixel alpha, no PNG decode, bitmap fonts only, no extra animations.
- Budget: host test times every screen per theme; frame must stay under a fixed ms limit, CPU while scrolling ≤ today's 17%.

## Host tests (`make -C player test`)
- Fake `/proc/net/arp`, mDNS/NetBIOS/DNS reply bytes, OUI lookup, type guess, magic packet bytes, ping stats, known-device diff.
- USB DAC: fake tool + fake capture source (env vars like `PLAYER_USBDISK`), drift logic (fill → drop/repeat), screen render.

## Backlog (owner 2026-12-11; append to `docs/roadmap.md` Backlog)
- Synced lyrics (.lrc). Equalizer. Bluetooth headphones + nearby Bluetooth scanner. Wi-Fi file drop.
- Ask the owner: drop "More formats: WAV, AAC/M4A, OGG"?

## Verification on the V1
- `make device` in colima, push, restart with `adb reboot` (not `start-stop-daemon`, which leaves two players), keys via `/dev/input/event2`.
- LAN: compare the list with the router's client list; WoL wakes a PC; ping gateway graph; DNS resolves; new phone on Wi-Fi triggers the alert.
- USB DAC: Mac sees the device in Sound output; music plays 30 min with no dropouts; ADB stays up; Back returns to Home.
- `top`: RSS and CPU during scan and USB DAC; log with dates in `player/README.md`.
- No commit unless asked; ask the date first.
