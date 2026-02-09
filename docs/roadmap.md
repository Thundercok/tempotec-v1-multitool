# Roadmap

## Phase 0: Identify (no risk)

- [x] USB enumeration in normal mode (see `hardware.md`)
- [x] Download the official V1 firmware into `work/firmware/`, record its sha256
- [x] Unpack the firmware: ISO + MD5 hash chain, no signature, SquashFS rootfs (see `firmware.md`)
- [ ] Decide the coprocessor link: USB HID (`hidraw` built in), Wi-Fi, or internal UART
- [ ] Open the case, photograph both sides of the board into `work/photos/`
- [ ] Read markings: SoC, flash (NAND or eMMC), Bluetooth chip, PMIC
- [ ] Locate candidate UART pads (TX/RX/GND near the SoC)

## Phase 1: Shell

- Path A, UART: 3.3 V USB-UART adapter at **3,000,000 baud** 8N1 on `ttyS2`
  (from `/proc/cmdline`). Capture the full boot log into `docs/bootlog/`.
- Path B, firmware mod: unpack the `.upt`, enable ADB, repack, flash from the SD card.
  - [x] `firmware/tools/upt_pack.py`, byte-identical stock rootfs rebuild
  - [x] `enable-adb` build verified offline (`work/firmware/v1.2/mod/v1.upt`)
  - [x] Write `docs/recovery.md`: A/B slots, `recovery_all.sh`, Sonix restore, USB mode conflict
  - [x] Flash `v1.3/mod-stock/v1.upt` (unpatched repack): accepted, boots (the 1.2 build failed on this 1.3 unit)
  - [x] Flash `v1.3/mod/v1.upt` (`enable-adb`), then `adb shell`: root shell (2026-12-01)
  - [x] Dump every MTD partition, record `/proc/mtd` and hashes (`firmware/tools/dump_mtd.sh`, hashes in `recovery.md`)
  - [x] `adboff` / `adbon` tested: `adboff` gives storage but double-mounts the card, `adbon` failed, and ADB stopped starting at boot (`recovery.md`, Step 4)
  - [x] Flash `v1.3/mod-usbmode/v1.upt`: "USB device mode" menu appears, Dock gives ADB
  - [x] Menu round trip: only Storage / Audio offered; Storage cannot take the UDC from ADB (card unmounted, not exported), Audio keeps ADB and the card (`recovery.md`)
  - [x] Card over USB with ADB up: `firmware/tools/v1_disk.sh` adds mass storage to the ADB gadget at runtime, no firmware patch (`recovery.md`)
  - [x] Read the `adbon` trace: it deletes the wrong gadget function and never starts ADB (`recovery.md`, Step 4)

Exit criterion: a root shell, plus a full flash dump saved off-device with its hash recorded.

## Phase 2: Link to the coprocessor

- Test USB host: OTG adapter + USB stick, watch `dmesg`.
- If USB host works and `cdc_acm` exists, use `/dev/ttyACM0`.
- Otherwise use a spare SoC UART on an internal test pad.

- [x] Line protocol drafted (`protocol.md`) and a V1-side client written in C
  (`link/`: flat-JSON parser and builder, line framing, fake board in the
  test). `make -C link test`: 51 checks pass on the Mac (2026-12-09). Not run
  on the V1 or against a real board; the transport is still undecided.
- [ ] Buy the ESP32-S3 board and radio modules (none owned yet, 2026-12-09); draft parts and pins in `parts.md`

## Phase 3: Radio board (ESP32-S3)

- CC1101 (SPI), PN532 (I2C/SPI), RDM6300 (UART), IR LED and receiver.
- Line protocol over serial, one JSON object per line. Its spec goes in `docs/protocol.md`.
- Firmware in `coprocessor/`. Bruce or GhostESP can serve as references.

## Phase 4: UI app on the V1

- Cross toolchain for `mipsel` matching the device's libc.
- LVGL on `/dev/fb0`, touch input from `/dev/input/event*`.
- Launch next to HiBy's player without replacing it.
- [x] Rockbox replaces HiBy's player (`v1.3/mod-rockbox`, flashed 2026-12-04,
  `archive/rockbox/docs/rockbox.md`). Still to check: playback at 44.1 and 48 kHz, six keys,
  settings saved on power-off, CPU against HiBy.
- [x] Own C player replaces Rockbox (`player/`, `player/README.md`).
  Flashed as `v1.3/mod-player-exfat`, running since 2026-12-09 18:13:
  FLAC and MP3, gapless, files over 2 GiB, exFAT card, Artists, Albums,
  saved queue, favourites, resume, Reload theme.
- [x] Player features added 2026-12-10, binary pushed to `/usr/data`, no
  reflash: delete to trash, shuffle all, scrolling titles, search, jump by
  letter, Recent and Top plays, one Settings page.
- [x] Physical keys: the owner says they work (2026-12-10).
- [ ] Player, still to check on the V1: sound over a long session, Top
  plays after several plays, card hot swap, flicker while scrolling.
- [ ] Player, measure later (owner, 2026-12-10): idle and playing CPU and
  RAM against HiBy.
- [x] USB storage from Settings and auto power off: tried on the V1
  2026-12-10, both work (`player/README.md`).
- [x] Fewer Home cards (groups), Shuffle all card, key lock, ReplayGain
  (2026-12-10, `player/README.md`). Bigger cards: layout not redone yet.
- [ ] Player, not built: headphone-unplug pause (`hardware.md`), visualiser.

## Backlog (owner, 2026-12-10: after the fundamentals)

- [ ] Font fallback for glyphs that show "?" in artist names.
- [ ] Card hot swap: mount the new card again with no reboot.
- [ ] Headphone-unplug pause: tried once, no signal found; try again later.
- [ ] More formats: WAV first (dr_wav, same family as dr_flac), then
  AAC/M4A and OGG.
- [ ] Bluetooth headphone output.
