# tempotec-v1-multitool

Turning a TempoTec Variations V1 (HiBy OS digital audio player) into a pocket
research tool: the V1 runs the touchscreen UI and stores captures on its
microSD card, and an external ESP32-S3 board does the radio work (Sub-GHz,
NFC, 125 kHz RFID, IR, Wi-Fi).

The layout follows Flipper One (a Linux host plus a microcontroller
coprocessor). The radio features are closer to Flipper Zero.

```
┌──────────── TempoTec V1 ────────────┐   USB OTG or   ┌──── ESP32-S3 board ────┐
│ HiBy OS (Linux, Ingenic X1600E?)    │  internal UART │ CC1101  (Sub-GHz)      │
│ LVGL/SDL app on /dev/fb0            │ ◄────────────► │ PN532   (13.56 MHz)    │
│ captures + logs on microSD          │  line protocol │ RDM6300 (125 kHz)      │
└─────────────────────────────────────┘                │ IR LED / receiver      │
                                                       └────────────────────────┘
```

## Status

Phase 0: identifying the hardware. Nothing on the device has been modified.

| Phase | Goal | State |
|---|---|---|
| 0 | Identify hardware and firmware format | in progress |
| 1 | Get a shell (UART or modified firmware) | not started |
| 2 | Confirm USB host or find an internal UART for the coprocessor | not started |
| 3 | Build the ESP32-S3 radio board and protocol | not started |
| 4 | UI app on the V1 | not started |

Details: [docs/roadmap.md](docs/roadmap.md). Confirmed facts and open
questions: [docs/hardware.md](docs/hardware.md).

## Tools

```bash
python3 tools/probe_v1.py          # find the V1 on USB (macOS), print what it exposes
python3 tools/probe_v1.py --json   # same, as JSON for logging into docs/
```

## Rules for this repo

- Back up first. Make a full flash dump and confirm Ingenic USB boot works
  before flashing anything.
- Never commit vendor firmware, flash dumps or keys. `work/` is gitignored for
  them; record their hashes in the docs instead.
- Record each finding in `docs/hardware.md` with its date and how it was
  observed, and keep confirmed facts apart from guesses.
- Only transmit (Sub-GHz, IR) or clone cards on hardware you own or have
  permission to test.
