# V1 to ESP32-S3 line protocol

Status: **draft v1, written 2026-12-09, nothing here has run against real
hardware.** No ESP32 has been bought yet. The V1 side is implemented and
tested on the Mac against a fake board (`link/`).

## Why a line protocol over any byte stream

The link is not chosen (`roadmap.md`, Phase 2). The V1 kernel has no
`cdc_acm` or `usbserial` (`hardware.md`), so a plain USB serial port from the
board will not appear. Candidates: an internal UART pad, USB HID
(`usbhid` and `hidraw` exist), or Wi-Fi TCP. The protocol only needs an
ordered byte stream, so the same messages work on all three.

## Framing

- One message per line, UTF-8, ended by `\n`. A `\r` before it is ignored.
- Longest line: **511 bytes**. A longer line is dropped whole, and the
  receiver resumes at the next `\n`.
- An empty line is ignored. Either side may send one first to resync.
- Each message is one **flat JSON object**: no nesting, no arrays, no
  floats, no `null`. Values are a string, a signed integer or `true`/`false`.
  This keeps the parser small enough for the V1 (55 MB of RAM).
- Strings escape only `\"`, `\\` and `\n`. Binary data (card UIDs, raw
  captures) goes as lower-case hex in a string.
- Keys are at most 15 bytes. At most 16 keys per message. A string value is
  at most 255 bytes. Anything over a limit makes the message invalid and it
  is dropped.
- Unknown keys are ignored. A message that is not valid is dropped; the V1
  counts them but never answers them.

## Messages

Three kinds, told apart by their first key.

| Kind | Sent by | Has | Example |
|---|---|---|---|
| Request | V1 | `id`, `cmd` | `{"id":7,"cmd":"ping"}` |
| Reply | board | `id`, `ok` | `{"id":7,"ok":true}` |
| Event | board | `ev` | `{"ev":"rfid","uid":"04a1b2c3"}` |

- `id` is a positive integer chosen by the V1. A reply repeats it. The V1
  must not reuse an `id` while it waits for the reply.
- A failed reply is `{"id":7,"ok":false,"err":"busy"}`. `err` is a short
  lower-case code (see below).
- The board answers every request within **2 s**, even if the work goes on.
  Long work is started by the request and reported by events.
- Events arrive at any time, also between a request and its reply.

## Commands (v1)

The first three are fixed. The radio commands are a **draft**: they will
change when the real chips are tested.

| `cmd` | Arguments | Reply fields | Notes |
|---|---|---|---|
| `hello` | `v` (V1's protocol version) | `v`, `fw`, `caps` | `caps` is a comma list: `subghz,nfc,rfid,ir`. First message after link up |
| `ping` | none | none | link check |
| `reset` | none | none | the board stops all work and clears its state |
| `rfid.read` | `ms` (timeout) | none | 125 kHz; result as event `rfid` |
| `nfc.read` | `ms` | none | 13.56 MHz; result as event `nfc` |
| `subghz.rx` | `khz`, `ms` | none | result as events `subghz` |
| `ir.send` | `proto`, `code` (hex) | none | transmit only on hardware you own |

Use `khz` for frequencies, as an integer (433920 means 433.92 MHz).

## Events (v1, draft)

| `ev` | Fields |
|---|---|
| `rfid` | `uid` (hex), `kind` (e.g. `em4100`) |
| `nfc` | `uid` (hex), `kind` (e.g. `mifare1k`), `sak` |
| `subghz` | `khz`, `len`, `data` (hex) |
| `ir` | `proto`, `code` (hex) |
| `log` | `msg` (free text, for debugging) |

## Error codes

`unknown` (command not known), `args` (missing or wrong argument),
`busy` (another job runs), `nochip` (that radio is not fitted),
`timeout`, `fail` (anything else).

## Link up

1. The V1 opens the stream and sends an empty line, then `hello`.
2. If no reply in 2 s, it retries `hello` up to 3 times, then shows
   "No radio board".
3. A `reset` request is sent on every new link, so a restarted V1 never
   inherits a running job.

## Not decided

- Which transport (UART, HID or Wi-Fi). It decides the framing underneath,
  not these messages.
- Whether the board needs its own power. Check the V1's USB current first
  (`roadmap.md`, Phase 2).
- Authentication on Wi-Fi. Not needed for a wire.
