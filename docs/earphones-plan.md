# Earphones: pause when they come out, and an EQ for the VE Zen 3 FE

Written 2026-12-26 with the V1 away. The jack was measured the same evening (below);
the EQs are on the card, not yet judged by ear.

## Pause when the plug comes out

**Result, 2026-12-26: the V1 cannot tell. Closed.** Measured on the V1 while the
owner put the VE Zen 3 FE in and out (how many times was not counted):

- ADC 2 stayed at about 1.76 V for 90 s, and again for 100 s. Averaged, it reads
  the same with the contact's supply on and off, and sinks towards the same 1.6 V
  as ADC 1 and 3: an input with nothing on it.
- Every pin of the chip (ports A to D) was read about eight times a second. No
  input changed level and stayed there. The short blinks were on PA15 and PA16,
  the interrupt of the touch panel, and on pins that belong to other circuits.

What is left is measuring the load with the DACs, which needs silence, so it
cannot pause a song. The plan as it was before the test:

**There is a way nobody has tried properly.** Read from the vendor's drivers:

- `sa_sound_switch` was loaded with a window of 0 to 3300 mV on ADC 1: any
  voltage counts as "in". That is why `headset/state` is always 1.
- `sa_earpods_adc` watches ADC 2, the microphone contact of the 3.5 mm jack, for
  the buttons of an in-line remote. Its supply (`aldo4`) comes on only when
  `/sys/devices/platform/earpods_adc/.../earpods_adc_sw` is switched on.
- `hiby_player` has that path in it. Our start-up never writes it. Probably it was
  off as well when the ADCs were compared on 2026-12-02 (Rockbox was running), so
  the contact had no supply. **Not confirmed.**
- A plug without a microphone puts that contact to ground: near 0 mV. With no
  plug it should float up to the supply. The driver itself waits for the voltage
  to leave 0 before it believes a button, which fits.

It fails if the V1's jack has no such contact, or the contact is not wired.

1. **The test, 1 minute, needs the owner at the V1.** `work/jack/jack-probe.sh`
   prints ADC 1 and 2 while the plug goes in and out. No sound, nothing written to
   the DACs or to flash, the switch goes back off. Go on if in and out are clearly
   apart, every time, five times.
2. **The player.** Reads the voltage five times a second while music plays from
   the jack; out for 0.4 s: pause, with the position kept. Going in never starts
   music. The driver would send Play for a plug going in, so `event3` has to be
   ignored then. A setting, on by default once it has proven itself.
3. **If the contact is not wired:** measuring the load with the DACs. It needs the
   amplifiers off, so only in silence or between songs. Too late for "pause when
   it comes out"; still good for knowing which earphones are in.

## EQ for the VE Zen 3 FE

**Nobody has published a measurement of them that I could find** (2026-12-26: 149
of the 151 graph collections on squig.link could be read; they have only the first
Zen). So these are starting points from what listeners write, not a correction.

- The Head-Fi listing says 150 ohm and 108 dB for 1 mW; the maker's own sheet was
  not found. By that they get about 116 dB from 1 V, so the few dB that an EQ
  takes away do not matter.
- Listeners: warm, thick mids, strong bass, treble less forward than the upper
  mids.

| File in `docs/eq/` | Does | For |
|---|---|---|
| `Zen 3 Balanced` | a little more deep bass, 2 dB less warmth at 250 Hz, 2 dB more air | first try |
| `Zen 3 Clear` | 3 dB less warmth, voices and air up | crowded mixes, rock, old recordings |
| `Zen 3 Deep` | 4 dB more under 80 Hz, warmth held back | electronic, quiet rooms |

All three take 4 dB off, so that going from one to the next compares the sound and
not the loudness. They go in a folder `EQ` on the card. While a song plays: hold
Play, Equalizer, and each Play is the next one. Foams and how they sit in the ear change the bass more than
these files do: same foams while comparing.

What would make it a real tuning: a measurement of this pair, or finding it by
ear with pairs of sounds, "which one is better", in the player.
