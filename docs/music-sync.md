# Auto music sync over Wi-Fi

Written 2026-12-25, brought up to date 2027-01-01. **Status: the
hand-started trial works. `v1-find`, the image install and the charging
loop are in the tree and host-tested. They still need a flash and an
on-device soak before anyone calls the sync automatic.**

Goal: drop an album into a folder on the Mac. The V1 fetches it by itself over
Wi-Fi while it charges at home.

**Verdict: yes, worth building.** The radio gives about 3 MB/s, the first trial
1.6 to 1.8 MB/s overall. An album of 300 MB takes about 3 minutes, and music
keeps playing.

**Where it helps:** when the V1 charges away from the Mac. On the Mac's own
cable, `host/v1drop` already copies the same folder over USB.

## Measured

2026-12-25, from the Mac to the V1 through the home router. 20 s per run,
random data, BusyBox `wget` against a small HTTP server on the Mac.

| Run | To | MB/s | CPU busy |
|---|---|---|---|
| 1 | `/dev/null` | 3.09 | 37% |
| 2 | card, with `sync` | 3.02 | 51% |
| 3 | `/dev/null` | 3.09 | 40% |
| 4 | card, with `sync` | 3.30 | 54% |
| 5 | card, with `sync`, a 48 kHz FLAC playing at volume 1 | 3.39 | 57% |

- The `/dev/null` figures count network headers; the data alone is about 3.0.
- **The card is not the limit**, the radio is.
- **Playback held:** the position moved 25.54 s in 25.54 s of real time, and the
  player logged no underrun. Nobody listened.
- Signal: -49 to -56 dBm, 72 Mb/s link, channel 3. The Mac was on 5 GHz.
- Bluetooth's programs were running with no headset connected.
- USB for comparison: 10 MB to the V1's RAM at 4.7 and 5.9 MB/s.

| Amount | Copy, at 3.0 MB/s | Copy and check |
|---|---|---|
| Album, 300 MB | 1 min 40 s | about 2 min |
| 10 GB | 56 min | about 1 h 10 min |

Calculated from the speeds; **the trial below was slower.** The check reads each
file back and takes its SHA-256: 13 MB/s from RAM, 12 MB/s from the card.

**Not measured:** a weak signal, a Bluetooth headset playing at the same time,
a wall charger.

## Trial on the V1

2026-12-25, `v1wifi.py` on the Mac and `v1-sync` started by hand on the V1, with
a made-up album: 10 FLACs of 16 MB, then one of 45 MB. All removed afterwards.

| Case | Result |
|---|---|
| 11 songs | all arrived, every SHA-256 the same as on the Mac |
| Time | 6 songs, 96 MB, in 59 s: **1.6 MB/s** with checks and pauses between files |
| Cut inside a file | stopped at 19.8 of 44.9 MB; the next run went on from that byte |
| A Mac with another key | refused, nothing copied |
| Second run | sends only what is missing |
| Afterwards | Wi-Fi address dropped, player state unchanged |

- At 1.6 MB/s an album of 300 MB takes about 3 min, and 10 GB about 1 h 45 min.
  Why it is slower than the 3 MB/s above was not looked into. The check
  explains only about 8 of the 59 s.
- Found and fixed here: `udhcpc` needs `v1-sync` to be executable; the first
  request on a new address can fail, so it is tried three times.
- Only tested in the container (`host/v1drop/test_v1wifi.py`, 17 tests), not on
  the V1: cable pulled out, damaged file, full card, read-only card.

### A real album

2026-12-25, *Rubber Soul* in 24 bit: 14 FLACs, 760 MB. Nothing was playing. The
copy was removed afterwards, because the card already has this album.

| Case | Result |
|---|---|
| 14 songs | all arrived, every SHA-256 the same as on the Mac |
| Time | 737 MB in 6 min 59 s: **1.76 MB/s** with checks |
| Cut | the ADB session closed at 23.3 of 53.1 MB; the next run went on from that byte |
| Second run | "nothing new" |
| Hidden file in the folder | not offered |
| Installed player without `rescan` | said so, nothing broke |

- `adb shell` sends HUP when it closes, and that stops the round. For a long
  trial start it with `setsid`.

### With the player that has `rescan`

2026-12-25, that player installed, 4 FLACs the card did not have, 188 MB, while
a song played at volume 0.

| Case | Result |
|---|---|
| Time | 90 s for the four, 2.1 MB/s with checks |
| Playback | position moved 82.0 s in 81.9 s, no new line in `faults.log`. Nobody listened |
| New songs | all four in the library index after the round, without a restart |
| Files | every SHA-256 the same as on the Mac |

### Try it

`v1wifi.py` needs `v1drop.py` in the same folder.

```
host/v1drop/v1wifi.py pair       # once, V1 on the USB cable
host/v1drop/v1wifi.py serve      # leave it running
adb push firmware/sync/v1-sync /tmp/v1-sync
adb shell '/tmp/v1-sync </dev/null'
```

## How it works

The V1 asks and the Mac answers. **The sync opens no port on the V1 and never
accepts a file somebody offers.** That is most of the security.

1. The V1 is charging and on Wi-Fi. It gets an address and finds the Mac.
2. It asks for the list: one line per file, with SHA-256, size and path.
3. It fetches each file it has not had before, checks it, and gives it its name.
4. It drops the address and tells the player to read the card again, once per
   round and only if a song arrived. Not when the player itself stops the round
   for USB storage: it reads the card afterwards anyway.

### Finding the Mac

1. Try the Mac's last known address, saved at pairing and after each sync.
2. If that fails, ask for the Mac's own `.local` name by mDNS. macOS answers
   without extra software: 38 ms in a test run on the Mac itself, not yet from
   the V1.

The trial did step 1 only, with the address saved at pairing. `v1-find`
now asks for the `.local` name written as line 3 of `sync.key` when the
saved address does not answer. Pair again after this cut so the V1 gets
that name. Host tests cover the reply parser; the live mDNS ask still
needs the V1 and the Mac on the same Wi-Fi.

### Address

- `udhcpc` works: an address in 3 s, tested with our own script.
- That script sets the address only. No default route and no DNS, so the V1 can
  reach the home network but not the internet.
- The lease is 3 hours. Ask again between albums.

### Pairing

- Once, over the USB cable: the Mac makes a random 32-byte key and puts it on
  the V1 with ADB. Having the cable in hand is the proof. Nothing to type.
- V1: `/usr/data/player/sync.key`, readable by root only. Mac: beside the state
  file of `v1drop`, readable by the owner only.
- Every request carries a random number and an HMAC-SHA256 made with the key.
  The Mac answers nothing else, so others on the Wi-Fi cannot take the music.
- The list comes back with an HMAC over that random number and the whole list.
  A false Mac cannot make one, and an old list cannot be used again.
- Each file must match the SHA-256 in the signed list, or it is thrown away.
- The songs themselves are not encrypted. Someone who can read the Wi-Fi
  traffic could copy them, but not change them.

### Resume after a cut

- A file arrives as `.v1-sync/<id>-<sha256>.part` on the card. `wget -c` continues it
  from where it stopped. BusyBox has `-c`; the Mac's server must support it.
- When the size and SHA-256 are right, it is renamed into its folder. The
  library never sees half a song.
- A wrong SHA-256 removes the `.part` and starts that file again, three times at
  most. A cut that still moved some bytes does not count as a try.
- When the Mac no longer answers, the round ends. The next one goes on.

### Add only, never delete

- Files go to `From Mac/`, as with `v1drop`, by the same rules for names, file
  types and unfinished downloads.
- A name that is taken by a different file is left alone and reported.
- Delivered files go on a list. **A song deleted on the V1 stays deleted.**
- `v1drop` keeps its list on the Mac. Both ways must share that one, or a
  deleted song returns by the other route.
- The V1 refuses a path that starts with `/` or contains `..`.
- 1 GB stays free on the card.

### Only while charging

- Condition: `ac/online` or `usb/online` in `/sys/class/power_supply` is 1.
- The player already keeps Wi-Fi on while charging (read from its code).
- Checked every second during a copy. If the cable comes out, it stops and keeps
  the `.part`.
- The V1 cannot tell a wall charger from the Mac's cable this way. The shared
  list keeps the two routes from sending a file twice.

## Where it runs

**On the V1** (`firmware/os/rootfs/`):

| File | Job |
|---|---|
| `usr/bin/v1-sync` | the script from `firmware/sync/`, plus a loop that starts a round every minute |
| `usr/bin/v1-find` | new C helper: the Mac's name to its address |
| `etc/init.d/rcS` | starts `v1-sync` after `v1-radio load`, never before the player |
| `etc/init.d/rcK` | stops `v1-sync` before it unmounts the card |
| `firmware/tests/test_os_scripts.sh` | cases for a cut, a bad key, a bad file, a full card |

`firmware/os/build.sh` now puts `v1-sync` and `v1-find` into the image,
and `rcS` starts `v1-sync loop` after `v1-radio load`. That image has
**not** been flashed. Until it is, push the two files by hand:

```sh
adb push firmware/sync/v1-sync /usr/bin/v1-sync
# v1-find must be the MIPS build, not a host binary
adb push v1-find.v1 /usr/bin/v1-find
adb shell 'chmod 755 /usr/bin/v1-sync /usr/bin/v1-find'
```

**On the Mac:** `host/v1drop/v1wifi.py`. It uses `v1drop`'s folder scan, name
rules and list of finished files, and listens on the home network only. It still
needs an automatic start.

## What the player needs

1. **A `rescan` command** for `--ctl`. Today it reads the card at start and
   after USB storage, so new songs would wait for the next start.
2. **Stop the sync before USB storage.** An open file on the card would block
   the unmount.
3. **A key for the listen link.** It is switched on now, and its sound page
   (port 8080, `/live`) asks for no key. On our own OS nothing asks for an
   address today; with one, anyone on the Wi-Fi could listen in during a sync.
4. Later, if wanted: one line in Settings with the last sync.

Points 1 to 3 come before it runs by itself. They are in the code and in
the installed player since 2026-12-25 (`player/README.md`). Point 1 was
tried on the V1, points 2 and 3 were not.

## Order of work

1. ~~Mac server, pairing, `v1-sync` run by hand: one album.~~ Done 2026-12-25.
2. ~~Player: points 1 to 3.~~ Installed 2026-12-25; points 2 and 3 not tried on
   the V1.
3. ~~`v1-find`, start with the system, tests.~~ In the tree 2027-01-01;
   host tests pass. **One flash is still needed.**
4. A 10 GB run on a wall charger, with a cut in the middle. **Not done.**
   Needs the flashed image, the Mac serving, and the V1 charging.
