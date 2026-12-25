# Bluetooth headphones (A2DP source)

Audio Lab > BT Headphones (tile 34). Code: `player/src/bthp.c` (radio, search,
pairing, reconnect), `audio.c` (output), `engine.c` (switching), `resample.c`.

## Use

- Play on a row connects or disconnects. Hold Play twice forgets.
- Search runs 30 s and lists audio devices only.
- The last headphones reconnect at the next start, unless you disconnected them.
- Link lost: the music pauses. It never jumps to the jack out loud. The player
  tries again after 4, 10, 20, 40 and 60 s, and stays paused once back.
- Their own buttons (play, pause, stop, next, previous) drive the music on any screen.
- Volume is the player's own (3 dB steps, in software).
- The radio goes off after 3 min with nothing linked.
- Bluetooth DAC and headphones share one radio: starting the DAC lets the headphones go.

## How the sound goes

Engine (32-bit) > resampler, only if the link runs at another rate > ALSA
`bluealsa` plug-in > `bluealsa`, which encodes (SBC, AAC, aptX, LDAC).

`snd_pcm_wait()` must not be used on that PCM: when `bluealsa` goes away it
spins for ever, and at the engine's real-time priority that froze the player.

## Checked on the V1, 2026-12-25

The V1's real plug-in and `bluealsa-cli`, against a stand-in `org.bluealsa`
service and a stand-in `bluetoothctl` (no headphones were in range):

| Check | Result |
|---|---|
| 96 kHz tone to a 48 kHz/16-bit link | level exact, rest -87 dB (dither) |
| 44.1 kHz tone to a 96 kHz/24-bit link | level exact, rest -91 dB (the file's own 16 bits) |
| Card and CPU fully loaded, 18 s | no gaps |
| 4.5 min of music, with one automatic track change | no gaps; the total after 5.6 min was one of 10 ms, in the last minute, which includes stopping the player |
| CPU, 48 kHz music | 4 % screen off, 6 % on (without the encoder) |
| Headphones hang, vanish, or the service dies | paused in place, player stays usable |
| Paused over 10 s | link's PCM closed, Play opens it again |
| Buttons, from a made-up input device | each does its one job |

With the real radio (no stand-in): it starts and searches from the screen, the
search ends after 30 s, and "Turn Bluetooth off" powers it down.

`bluetoothctl` output was captured from the real one on the same day.

## Not confirmed

- Pairing and sound with real headphones, and which codec they pick.
- CPU and battery with the real encoder; Wi-Fi and Bluetooth at once.
- That real headphones' buttons arrive under the name `... (AVRCP)`.
