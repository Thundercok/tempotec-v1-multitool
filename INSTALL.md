# Install the alpha on a TempoTec V1

**Read this first.**

- This replaces the V1's system. It has run on **one** V1, the author's. Yours may
  differ. If it goes wrong you may have to rescue it, and in the worst case it may
  not start again. There is no warranty.
- It is for the **TempoTec *Variations* V1 with firmware 1.3**: 240×320 screen, two
  CS43131. The older TempoTec V1 and V1-A have nearly the same name and are other
  machines. Do not flash those, nor firmware 1.4, which was not tried.
- You lose what the stock system has and this does not: streaming, AirPlay,
  DSD, AAC, Ogg, Opus, APE. USB DAC is in this player (Connect > USB DAC);
  it was started and played to on the author's V1. See
  [the list](https://github.com/Thundercok/tempotec-v1-multitool#what-it-does-not-do).
- **Anyone who plugs a cable into the V1 has full access to it** (root over adb,
  always on). That is also how you rescue it.
- Your music is not touched. Keep a copy anyway.

You need: a microSD card reader, a Mac or Linux computer, a V1 charged above 40 %.

## 1. Get two files

1. This project's release: [Releases](https://github.com/Thundercok/tempotec-v1-multitool/releases).
   Unpack `v1-multitool-….zip`.
2. TempoTec's own firmware **1.3**. It is theirs, so it is not part of the release,
   and it is not on [their download page](https://www.tempotec.net/pages/firmware-download)
   either: that stops at 1.2, and 1.3 came over the air. The Sonix project keeps a copy
   of it, in two parts:

   ```sh
   from=https://github.com/mr-f0xx/sonix-player-tempotec-v1/raw/1.8.0/sonix-packer/firmware-input
   curl -LO $from/v1.zip.part1
   curl -LO $from/v1.zip.part2
   cat v1.zip.part1 v1.zip.part2 > stock-1.3.zip
   unzip stock-1.3.zip -d stock-1.3
   ```

   You need the `v1.upt` out of it (39,925,760 bytes, md5
   `91fd8a5f4772c2c4a0e4456a77bda8bc`; the next step checks it). It is the same file the
   author's V1 was made with. Keep it: it is your way back.

## 2. Make the image

```sh
brew install squashfs xorriso                                          # macOS
sudo apt install python3 squashfs-tools xorriso libarchive-tools       # Debian, Ubuntu

cd v1-multitool-…
sh firmware/make-image.sh path/to/stock-1.3/v1.upt
```

It refuses anything but the 1.3 package, puts the image together and checks it. At
the end it must say `Ready: image/v1.upt`. If it does not, stop.

## 3. Flash it from the stock player

1. Put the card in the reader. Copy `image/v1.upt` **and** `image/v1_md5.txt` to the
   top of the card, not into a folder. Eject the card properly.
2. Card back into the V1. In the stock player's settings, choose the firmware
   update from the card.
3. Leave it alone until it has restarted. On the author's V1 the alpha was back after
   33 s (flashed over USB from an earlier version of this system, not from the stock one).

The first start reads your card. That took about 25 s for 2,171 songs; you can
listen meanwhile.

If the V1 does not come up: switch it off and on once more. An image that has not
yet run well for 20 seconds sends the next start to the recovery system, which
installs `v1.upt` from the card. So put TempoTec's own `v1.upt` and `v1_md5.txt` on
the card before that second start. This path was built and its parts were tested,
but no start has failed yet, so it is **not proven**.

## 4. Later versions

A new player needs no flashing:

```sh
brew install android-platform-tools      # or: sudo apt install adb
adb push player.v1 /usr/data/player/bin/player.new
adb shell 'chmod 755 /usr/data/player/bin/player.new && mv /usr/data/player/bin/player.new /usr/data/player/bin/player && sync && reboot'
```

If a pushed player crashes at the start, the one inside the image takes over.
To drop the pushed one: `adb shell rm /usr/data/player/bin/player`, then restart.

USB storage, Rescue ISO, USB DAC, logins over the cable and Bluetooth DAC need four scripts. Images made from a
release after 2026-12-29 carry them (`/usr/bin/v1-usbdisk`, `/usr/bin/v1-usbdac`,
`/usr/bin/v1-hid`, `/usr/bin/v1-bt-dac`).
On an image made from `v0.1.0-alpha.2` or older, push them once from a clone;
copies in `/usr/data` are used first, so this also updates them:

```sh
adb shell mkdir -p /usr/data/bin /usr/data/player/bin
adb push firmware/tools/device/v1-usbdisk /usr/data/bin/v1-usbdisk
adb push firmware/tools/device/v1-usbdac /usr/data/bin/v1-usbdac
adb push player/tools/device/v1-hid /usr/data/bin/v1-hid
adb push player/tools/bt-dac.sh /usr/data/player/bin/bt-dac.sh
adb shell 'chmod 755 /usr/data/bin/v1-usbdisk /usr/data/bin/v1-usbdac /usr/data/bin/v1-hid && sync'
```

## Back to TempoTec's system

With the V1 on the cable and TempoTec's `v1.upt` on the computer:

```sh
sh firmware/flash.sh path/to/stock-1.3/v1.upt
```

It copies the package to the card, checks it there and restarts into the recovery
system, which writes it. The same steps have written our own images. Going back to
the stock 1.3 this way has **not been tried** since the change to our own system.

## The keys

| Key | Does |
|---|---|
| Prev, Next | move; hold: faster, then letter by letter |
| Play | open, choose; hold: options of the thing you are on |
| Power | back; hold 1 s: Home |
| Volume | always the volume |

In Now Playing, hold Play for Controls: shuffle, queue, equalizer, sleep timer, speed.

## Something is wrong

Open an [issue](https://github.com/Thundercok/tempotec-v1-multitool/issues) with what
you did, what you saw, your stock firmware version, and, if adb works, the output of:

```sh
adb shell 'cat /tmp/v1-ui.log /tmp/v1-player-launcher.log; dmesg | tail -50'
```

Read it before you post it. It can hold names of files on your card and of your Wi-Fi.
