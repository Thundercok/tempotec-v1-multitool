# Device proof for v0.2.0-alpha

Host tests do not prove the V1. Run this on the author's Variations V1
after installing the player from this cut. Write the date, what you did,
and pass / fail / skip next to each line. A skip needs a reason.

This list covers what is on `main` now, including the 2027-01-02 listening
screens from PR #2, and the new `v1-usbdac` script. Automatic Wi-Fi sync
needs a **flash** of an image that carries `v1-sync` and `v1-find`; a
player-only push is not enough for that part.

## Before you start

- Charge above 40 %. Keep TempoTec 1.3 `v1.upt` on hand.
- Push the new player, reboot, confirm one `player` process.
- Push `firmware/tools/device/v1-usbdac` if the image is older than this
  cut. The computer-visible name **TempoTec V1** comes from that script.
- `adb shell 'cat /tmp/v1-ui.log /usr/data/player/faults.log'` after each
  group. A new fault line is a fail.

## Player already on the V1

- [ ] Cold start: Home appears, keys work, a FLAC plays from the jack.
- [ ] USB DAC: Connect > USB DAC, computer sees the V1, music plays,
      volume keys change the V1, Back returns, ADB comes back.
- [ ] USB DAC name: the computer lists **TempoTec V1**, not `composite-adb`.
- [ ] USB storage: lend the card, eject on the computer, library returns.
- [ ] Deck groups open: Logins, Around you, Computer, Programs, Signals.

## Listening screens from PR #2 (computer-only until you tick them)

- [ ] Compact lists, Readability, Pinned settings: each switch sticks
      after a restart.
- [ ] Focus view from Controls > View: title, times, next songs.
- [ ] Rate a song 1–5; Music > Lists > Rated songs shows it first.
- [ ] Adaptive Loudness and Dynamic EQ: Off / Gentle / Standard (or
      Medium) change the sound; Off is the default after a fresh settings
      folder.
- [ ] Crossfade 1–3 s across folders; same folder stays gapless.
- [ ] Queue: reorder an added song; clear asks first.
- [ ] Card Actions: copy, rename, trash, restore. A cut copy recovers.
- [ ] IR AV scenes send the built-in sequence (needs the IR LED).

## Still untried on hardware

- [ ] Bluetooth headphones with a real pair: scan, play, volume, link
      lost pauses, reconnect.
- [ ] Bluetooth DAC with a phone, heard on the jack.
- [ ] Throw to TV with a real renderer.
- [ ] Wake a PC that is actually asleep.
- [ ] CUE sheet, AIFF, `.m3u` from the card.
- [ ] Tag Watch with a real tag, music playing.
- [ ] Passkey on a real site, not only the Safari test page.
- [ ] Snoop log while a Mac really sleeps.
- [ ] `player --ctl reread` after retagging a file in place: the new
      title shows. `rescan` alone may keep the old one.

## Hardening in this cut

- [ ] Join a Wi-Fi network; `ls -l /usr/data/player/wifi.txt` shows
      `-rw-------`.
- [ ] A playlist that names `/etc/...` or a path above the card does not
      play that file.

## Wi-Fi music sync (needs a flash or a hand push)

- [ ] Pair again so `sync.key` has the Mac `.local` name on line 3.
- [ ] Mac: `v1wifi.py serve`. V1 charging, on Wi-Fi.
- [ ] One album arrives under `From Mac/`, hashes match, player rescans.
- [ ] Change the Mac's address (or use a new lease): `v1-find` still
      reaches it.
- [ ] Pull the charge cable mid-copy: the round stops, the `.part` stays,
      the next charge continues.
- [ ] After a flash: reboot, wait a minute, confirm `v1-sync loop` is
      running and a round starts only while charging.

## Soak (release bar, not this evening)

- [ ] Overnight play, screen off, no new `faults.log` line.
- [ ] 10 GB sync on a wall charger, with one cut in the middle.

When a line fails, keep the log and the card path. Do not mark a host
test as a device pass.
