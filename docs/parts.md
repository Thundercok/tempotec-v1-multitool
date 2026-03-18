# Parts and wiring: ESP32-S3 radio board

Status: **draft, 2026-12-09. Nothing is bought, nothing is wired, and no
part below has been tested.** This list comes from general knowledge of these
modules, not from a datasheet check in this repo. Before buying, check each
item against the seller's page and the chip datasheet. Prices are left out on
purpose: they change.

Legal: transmit (Sub-GHz, IR) and clone cards only on hardware you own or have
permission to test (`README.md`, rules).

## Parts

| # | Part | Why | Check before buying |
|---|---|---|---|
| 1 | ESP32-S3 dev board with native USB (DevKitC-1 style) | the coprocessor | 3.3 V logic; which GPIOs are free; PSRAM variant (octal PSRAM uses GPIO 35 to 37) |
| 2 | CC1101 module | Sub-GHz, SPI | 3.3 V only; antenna and matching for your band (315, 433, 868 or 915 MHz) |
| 3 | PN532 NFC module | 13.56 MHz | has I2C, SPI and UART mode switches; supply range |
| 4 | RDM6300 module and its coil | 125 kHz | supply is 5 V; measure the TX level, expected 3.3 V (unconfirmed) |
| 5 | IR receiver (38 kHz, 3.3 V part) | learn remotes | pinout of the exact part |
| 6 | IR LED (940 nm), small NPN transistor, resistors | send | the GPIO cannot drive the LED directly: use the transistor |
| 7 | Breadboard, jumper wires, pin headers | build | none |
| 8 | USB-UART adapter that does 3,000,000 baud (FT232H or CP2102N) | V1 console on `ttyS2`, also useful to test the link | the baud rate on the listing, not just "supports high speed" |
| 9 | Multimeter | check levels before connecting the V1 | none |

Not needed yet: a case, a battery for the ESP32 board (see "Power").

## Pins (draft)

For a DevKitC-1 style board. Check it against the pinout of the board you buy.
Avoid GPIO 0, 3, 45, 46 (strapping), GPIO 19 and 20 (native USB), and the
flash and PSRAM pins.

| Function | ESP32-S3 GPIO | Module pin |
|---|---|---|
| CC1101 SCK | 12 | SCK |
| CC1101 MOSI | 11 | MOSI (SI) |
| CC1101 MISO | 13 | MISO (SO) |
| CC1101 CS | 10 | CSN |
| CC1101 GDO0 | 4 | GDO0 |
| CC1101 GDO2 | 5 | GDO2 |
| PN532 SDA | 8 | SDA |
| PN532 SCL | 9 | SCL |
| PN532 IRQ | 6 | IRQ |
| RDM6300 RX (from its TX) | 18 | TX |
| IR receiver out | 15 | OUT |
| IR LED drive | 16 | transistor base, through about 1 kohm |
| Link to the V1, TX | 1 | to the V1 RX |
| Link to the V1, RX | 2 | from the V1 TX |

Supply and ground:

- CC1101 and PN532 and the IR receiver run from the board's 3.3 V.
- RDM6300 runs from 5 V (the board's 5V pin). Join its ground to the board's.
- IR LED: 5 V or 3.3 V, a resistor sized for the LED current, switched by
  the transistor.
- All grounds are common, and common with the V1 if a UART is used.

## Power (not decided)

- How much current the V1's USB port can give, and whether it can act as a USB
  host at all, is **not known** (`roadmap.md`, Phase 2). The RDM6300 and a
  PN532 may draw more than a phone port is meant to give.
- Safe start: power the board from the Mac or a power bank, and connect only
  the data link to the V1.

## The link to the V1 (not decided)

Order to try, cheapest first. Each needs the V1 connected over ADB.

1. **UART on a spare SoC pin.** `ttyS2` is the console at 3 Mbaud, so use
   another UART. The pads are not located yet (`hardware.md`). The V1's logic
   level is unknown: measure it before joining a 3.3 V ESP32 pin to it, and
   add a level shifter if it is 1.8 V.
2. **USB HID** from the ESP32-S3's native USB, if the V1 can host. The kernel
   has `usbhid` and `hidraw` but no `cdc_acm`.
3. **Wi-Fi TCP.** The V1 already has Wi-Fi (BCM43438). Slowest to set up, no
   wires, and needs the board to join the V1's network or the V1 to join the
   board's.

Whichever it is, the messages are the ones in `protocol.md`.

## Order of work once parts arrive

1. ESP32 alone: flash a hello firmware, talk to it from the Mac with
   `link/` over USB serial (the Mac has CDC-ACM even though the V1 does not).
2. Add one radio at a time: CC1101, then PN532, then RDM6300, then IR. Check
   each in isolation before adding the next.
3. Connect to the V1 with the link chosen above.

## Open questions

- Which band for the CC1101 (and so which antenna).
- Whether the V1 can power, or host, the board.
- Whether one board fits in a case with the V1 or hangs off a cable.
