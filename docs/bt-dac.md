# Bluetooth DAC mode (A2DP sink)

The V1 receives audio from a phone over Bluetooth and plays it on its own DAC.

**Status (2026-12-15):** stage 1, `player/tools/bt-dac.sh`, ran on a V1 with a
phone (AAC, 44.1 kHz; transport running, DAC held by `bluealsa-aplay`; nobody
has confirmed by ear). Stage 2, the player screen with automatic pairing,
is written and host-tested but has **not** run on a V1.

## What the V1 has (probes over ADB, 2026-12-14)

| Item | Seen |
| --- | --- |
| Stack | BlueZ 5.54 `bluetoothd -E -C`, `dbus-daemon --system`; Broadcom `bsa_server` installed but not running |
| Controller | `hci0` on UART (`/dev/ttyS0`), patch `BCM4343A1_001.002.009.1010.1030.hcd` loaded by `brcm_patchram_plus`; `Powered: no`, `hci0 DOWN` until something powers it |
| Audio daemon | `bluealsa` v4.1.1 (HiBy build: has a `UAT` codec); stock instance `bluealsa -p a2dp-source --a2dp-volume` |
| Sink support | `bluealsa --help` lists `a2dp-sink` with SBC, AAC, aptX, aptX-HD, LDAC, UAT. Listed means compiled in; which ones a phone actually negotiates and the V1 decodes in real time is unverified |
| Tools | `bluealsa-aplay`, `bluealsa-cli`, `bluetoothctl`, `hciconfig`, `hcitool`, `hcidump`, `libsbc.so.1.3.0` |
| Config | `/etc/alsa/conf.d/20-bluealsa.conf`, `/etc/dbus-1/system.d/bluealsa.conf`; no file under `/etc` names `bluealsa` otherwise, so what starts the stock instance is unknown |
| DAC | card 0 `hibysoundcard`, device 0 `x1600-i2s-pcm cs43198-hifi-0`, one playback subdevice |
| Kernel | `4.4.94+`, no `/proc/config.gz` |

## Stage 1: `bt-dac.sh`

```
bt-dac.sh start [--take]   receive A2DP and play it on the DAC
bt-dac.sh status           what runs, what is connected, what the DAC gets
bt-dac.sh stop             undo start
```

`start`:

1. Needs the DAC's playback substream free. Our player keeps it open after the
   first track, so `--take` stops a holder whose name is `player` (nothing
   else). `adb reboot` brings the player back.
2. Powers the controller (`bluetoothctl power on`, `hciconfig hci0 up` as a
   fallback) and remembers whether it was off.
3. Stops the stock source, saves its argv and starts
   `bluealsa -p a2dp-sink -c SBC -c AAC -c aptX -c aptX-HD -c LDAC` as
   `org.bluealsa` (no D-Bus suffix, see "Result on the V1"). If the codec list
   is refused, it retries with bluealsa's defaults. If something restarts the
   stock source, it stops and prints that process's parent.
   `BT_DAC_DBUS_SUFFIX=sink` opts in to running beside the stock source with
   `-B sink`; on the V1 that pairs but does not play.
4. Sets `DOP_EN` 0, `Output Port Switch` 2 (headset) and `Mute Output` 0, as the
   player does. It refuses to play if `Output Port Switch` cannot be set: the
   V1 restarted during playback with it at 0 (player/src/audio.c).
5. Starts `bluealsa-aplay -v -D plughw:0,0 00:00:00:00:00:00` (any phone).
   `plughw` converts any format or rate that `hw` would refuse.
6. Makes the V1 pairable and discoverable.

Phone volume is applied in software by bluealsa (no `--a2dp-volume` on the
sink). The DAC attenuation stays where the player last set it.

`stop` ends the sink and `bluealsa-aplay`, turns discoverable off, restarts the
stock source with its saved argv if `start` had stopped it, and powers the
controller off if it was off before. Everything is also gone after
`adb reboot`. Logs and pid files: `/tmp/bt-dac/`.

Environment overrides (`BT_DAC_*`) exist for the PCM, codecs, D-Bus suffix,
paths and the settle time; see the top of the script.

### Try it on the V1

```sh
adb push player/tools/bt-dac.sh /usr/data/player/bin/bt-dac.sh
adb shell 'chmod 755 /usr/data/player/bin/bt-dac.sh && /usr/data/player/bin/bt-dac.sh start --take'
```

### Pairing (stage 1: by hand)

BlueZ needs an agent to accept a new phone; stage 2 adds one. Until then:

```sh
adb shell
bluetoothctl
agent NoInputNoOutput
default-agent
```

On the phone, pick "TempoTec V1". Answer `yes` to each `(yes/no)` question in
`bluetoothctl`, then `trust <phone MAC>` and `quit`. A trusted phone reconnects
without the agent.

Play something on the phone, then:

```sh
adb shell '/usr/data/player/bin/bt-dac.sh status; top -b -n 1 | head -15'
```

`status` shows the connected PCM with its codec and rate, and who holds the
DAC. The V1 kernel has no `/proc/asound`, so the holder is the pid that has
`/dev/snd/pcmC0D0p` open (found by scanning `/proc/*/fd`). `top` shows what decoding costs the CPU (LDAC is the one to watch;
not measured yet). To end: `bt-dac.sh stop`, then `adb reboot` for the player.

### Result on the V1 (2026-12-15)

The `-B sink` D-Bus suffix does not work. Tried with a phone paired:

- `bluealsa -p a2dp-sink -B sink` starts and takes the name `org.bluealsa.sink`.
- `bluealsa-aplay -B sink` then fails at `Open` on `org.bluealsa.PCM1`:
  `Rejected send message ... destination="org.bluealsa.sink"`.
- `/etc/dbus-1/system.d/bluealsa.conf` allows owning `org.bluealsa.sink` but
  only allows sending to `send_destination="org.bluealsa"`. The file is on the
  read-only rootfs, so the policy cannot be widened.
- The phone pairs and connects (A2DP, AAC 44.1 kHz) but nothing plays.

So the default is no suffix: `bt-dac.sh start --take` stops the stock source
and runs the sink as `org.bluealsa`. Checked with a phone
playing: transport `Running`, AAC S16_LE 44.1 kHz stereo, `bluealsa-aplay`
holding the DAC. Phone volume is bluealsa's software volume; there is no
`Master` mixer, so `bluealsa-aplay` logs "Mixer element not found" (harmless).

## Stage 2: Bluetooth DAC screen

**Status (2026-12-15):** written, host-tested (`tests/test_btdac.c`, stub
scripts, in `make check`). **Not run on a V1 yet.**

Audio Lab > Bluetooth DAC (tile 30, `player/src/btdac.c`). PLAY starts, PLAY
again stops, BACK stops and leaves.

- Start: the player stops playback, saves its position, closes its PCM
  (`engine_halt`, `audio_close`), then runs `bt-dac.sh start` in a child (no
  `--take`: the player already let go). If the USB DAC is live it refuses.
- Pairing agent: no `libdbus` needed. The player runs `bluetoothctl` as a
  child, sends `agent NoInputNoOutput`, `default-agent`, `pairable on`,
  `discoverable on`, answers `yes` to every `(yes/no)` prompt and sends
  `trust <mac>` when a phone shows `Paired: yes`. The agent lives only while
  the screen is on, so pairing is open exactly then (any phone in range can
  pair; the screen says so).
- Link: every 2 s the player runs `bluealsa-aplay -L` into a file and shows the
  first A2DP device's name, codec and rate. The `-L` line format is parsed
  tolerantly (name before the first `, `, `A2DP (codec)`, `N Hz` or `N kHz`)
  and is unverified on the V1: if the name or rate is blank there, fix
  `btdac_parse_list`.
- Auto-off is held while the sink is on.
- Stop: kills the agent, runs `bt-dac.sh stop`. The next track you play opens
  the PCM again.
- Paths: `/usr/data/player/bin/bt-dac.sh` (push it there, see stage 1);
  `BTDAC_SCRIPT`, `BTDAC_BTCTL`, `BTDAC_APLAY`, `BTDAC_TMP` override.

Still open:

- Phone volume to the DAC's own attenuation instead of software scaling.
- Whether `bluetoothctl` reads piped stdin without a tty on the V1 (BlueZ
  5.54 does on desktops; try it).
- Reconnecting a trusted phone with the screen off: the agent is not running,
  and the stock source is back, so it will not play.
