# V1 standalone player.
#
#   make test            host unit tests (decoder, EQ...) and the UI render check
#   make device          V1 binary: build/player (uses CC for the MIPS toolchain)
#   make elf-report      ELF report of $(OUT); fails above GLIBC_2.22
#
# Device build with the glibc 2.22 toolchain (tools/toolchain/, docs/build.md):
#   make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1

CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -std=gnu99
# 64-bit file offsets: stat and fopen fail on files over 2 GiB otherwise
# (32-bit V1; a 2.5 GB FLAC was missing from the library).
CPPFLAGS += -Isrc -Ithird_party -D_FILE_OFFSET_BITS=64
OUT     ?= build/player

CORE = src/decode.c src/vendor_impl.c src/font_data.c src/gfx.c src/input.c \
       src/audio.c src/library.c src/engine.c src/eq.c src/autoeq.c src/crossfeed.c src/tempo.c src/bookmark.c src/vis.c src/settings.c src/tags.c src/lyrics.c src/playlist.c src/cue.c src/backlight.c \
       src/index.c src/cover.c src/jpeg.c src/png.c src/v1_display.c src/v1_dac.c src/wifi_ui.c \
       src/modem.c src/toolbox.c src/netdiag.c src/sysinfo.c src/serial_ui.c src/smartpl.c src/remote.c src/usbplug.c src/btdac.c src/ducky.c src/hidkbd.c src/cast.c src/ui.c

.PHONY: test test-drivers check check-elf device elf-report clean render check-bt-dac

# Host: the same code with the device parts stubbed out.
tests/test_decode: tests/test_decode.c src/decode.c src/vendor_impl.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_decode.c src/decode.c src/vendor_impl.c -lm

tests/render_ui: tests/render_ui.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/render_ui.c $(CORE) -lm -lpthread

tests/test_eq: tests/test_eq.c src/eq.c src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_eq.c src/eq.c -lm

tests/test_autoeq: tests/test_autoeq.c src/autoeq.c src/eq.c src/autoeq.h src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_autoeq.c src/autoeq.c src/eq.c -lm

tests/test_crossfeed: tests/test_crossfeed.c src/crossfeed.c src/eq.c src/crossfeed.h src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_crossfeed.c src/crossfeed.c src/eq.c -lm

tests/test_vis: tests/test_vis.c src/vis.c src/eq.c src/vis.h src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_vis.c src/vis.c src/eq.c -lm -lpthread

tests/test_tags: tests/test_tags.c src/tags.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_tags.c src/tags.c

tests/test_lyrics: tests/test_lyrics.c src/lyrics.c src/tags.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_lyrics.c src/lyrics.c src/tags.c

tests/test_playlist: tests/test_playlist.c src/playlist.c src/library.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_playlist.c src/playlist.c src/library.c

tests/test_jpeg: tests/test_jpeg.c src/jpeg.c src/png.c src/cover.c src/tags.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_jpeg.c src/jpeg.c src/png.c src/cover.c src/tags.c -lpthread

tests/test_drivers_tools: tests/test_drivers_tools.c src/v1_display.c src/v1_dac.c src/wifi_ui.c src/gfx.c src/font_data.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_drivers_tools.c src/v1_display.c src/v1_dac.c src/wifi_ui.c src/gfx.c src/font_data.c -lm

tests/test_modem: tests/test_modem.c src/modem.c src/vis.c src/eq.c src/modem.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_modem.c src/modem.c src/vis.c src/eq.c -lm -lpthread

tests/test_cue: tests/test_cue.c src/cue.c src/cue.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_cue.c src/cue.c

tests/test_cast: tests/test_cast.c src/cast.c src/cast.h src/remote.c src/remote.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_cast.c src/cast.c src/remote.c -lpthread

tests/test_remote: tests/test_remote.c src/remote.c src/remote.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_remote.c src/remote.c

tests/test_usbplug: tests/test_usbplug.c src/usbplug.c src/usbplug.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_usbplug.c src/usbplug.c

tests/test_btdac: tests/test_btdac.c src/btdac.c src/btdac.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_btdac.c src/btdac.c

tests/test_toolbox: tests/test_toolbox.c src/toolbox.c src/toolbox.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_toolbox.c src/toolbox.c -lm

tests/test_netdiag: tests/test_netdiag.c src/netdiag.c src/netdiag.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_netdiag.c src/netdiag.c

tests/test_sysinfo: tests/test_sysinfo.c src/sysinfo.c src/sysinfo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_sysinfo.c src/sysinfo.c

tests/test_tempo: tests/test_tempo.c src/tempo.c src/tempo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_tempo.c src/tempo.c -lm

tests/test_bookmark: tests/test_bookmark.c src/bookmark.c src/bookmark.h src/settings.c src/settings.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_bookmark.c src/bookmark.c src/settings.c

tests/test_serial: tests/test_serial.c src/serial_ui.c src/serial_ui.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_serial.c src/serial_ui.c

tests/test_smartpl: tests/test_smartpl.c src/smartpl.c src/smartpl.h src/index.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_smartpl.c src/smartpl.c

tests/test_ducky: tests/test_ducky.c src/ducky.c src/ducky.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_ducky.c src/ducky.c -lm

tests/test_hidkbd: tests/test_hidkbd.c src/hidkbd.c src/ducky.c src/hidkbd.h src/ducky.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_hidkbd.c src/hidkbd.c src/ducky.c -lm

test-drivers: tests/test_drivers_tools
	./tests/test_drivers_tools

check: tests/test_decode tests/render_ui tests/test_tags tests/test_lyrics tests/test_playlist tests/test_jpeg tests/test_eq tests/test_autoeq tests/test_crossfeed tests/test_tempo tests/test_bookmark tests/test_serial tests/test_smartpl tests/test_vis tests/test_drivers_tools tests/test_modem tests/test_cue tests/test_toolbox tests/test_netdiag tests/test_sysinfo tests/test_remote tests/test_usbplug tests/test_btdac tests/test_ducky tests/test_hidkbd tests/test_cast
	./tests/test_eq
	./tests/test_autoeq
	./tests/test_crossfeed
	./tests/test_tempo
	./tests/test_bookmark
	./tests/test_serial
	./tests/test_smartpl
	./tests/test_vis
	./tests/test_lyrics
	./tests/test_jpeg
	./tests/test_playlist
	./tests/test_drivers_tools
	./tests/test_modem
	./tests/test_cue
	./tests/test_toolbox
	./tests/test_netdiag
	./tests/test_sysinfo
	./tests/test_remote
	./tests/test_usbplug
	./tests/test_btdac
	./tests/test_ducky
	./tests/test_hidkbd
	./tests/test_cast

test: tests/test_decode tests/render_ui tests/test_tags tests/test_lyrics tests/test_playlist tests/test_jpeg tests/test_eq tests/test_autoeq tests/test_crossfeed tests/test_tempo tests/test_bookmark tests/test_serial tests/test_smartpl tests/test_vis tests/test_drivers_tools tests/test_modem tests/test_cue tests/test_toolbox tests/test_netdiag tests/test_sysinfo tests/test_remote tests/test_usbplug tests/test_btdac tests/test_ducky tests/test_hidkbd tests/test_cast
	./tests/test_eq
	./tests/test_autoeq
	./tests/test_crossfeed
	./tests/test_tempo
	./tests/test_bookmark
	./tests/test_serial
	./tests/test_smartpl
	./tests/test_vis
	./tests/test_modem
	./tests/test_cue
	./tests/test_toolbox
	./tests/test_netdiag
	./tests/test_sysinfo
	./tests/test_remote
	./tests/test_usbplug
	./tests/test_btdac
	./tests/test_ducky
	./tests/test_hidkbd
	./tests/test_cast
	sh tests/run_decode.sh
	sh tests/run_tags.sh
	./tests/test_lyrics
	./tests/test_jpeg
	./tests/test_playlist
	sh tests/run_ui.sh
	$(MAKE) check-elf
	./tests/test_drivers_tools

# run_elf.sh needs a host that builds ELF with glibc (readelf reads only ELF).
# On macOS it runs in a Debian container instead; the copy drops the Mach-O
# test binaries so the container rebuilds them. Needs Docker.
check-elf:
ifeq ($(shell uname -s),Darwin)
	docker run --rm -v "$(CURDIR)":/p:ro debian:stable-slim sh -c \
		'apt-get update -qq >/dev/null && apt-get install -y -qq build-essential binutils >/dev/null && cp -r /p /w && cd /w && rm -f tests/test_tags && sh tests/run_elf.sh'
else
	sh tests/run_elf.sh
endif

render: tests/render_ui

# tools/bt-dac.sh against stub bluealsa/bluetoothctl/amixer; ~40 s (real sleeps).
# The script and the test read /proc, so on a host without it (macOS) the test
# runs in an Alpine container under BusyBox sh, as on the V1. Needs Docker.
check-bt-dac:
ifeq ($(wildcard /proc/self/status),)
	docker run --rm -v "$(CURDIR)":/p:ro alpine \
		sh -c 'cp -r /p /w && busybox sh /w/tests/test_bt_dac.sh "busybox sh"'
else
	sh tests/test_bt_dac.sh
endif

# V1: framebuffer, evdev keys, ALSA output.
device:
	mkdir -p $(dir $(OUT))
	$(CC) $(CFLAGS) -DPLAYER_DEVICE -DPLAYER_ALSA $(CPPFLAGS) -o $(OUT) \
	    src/main.c $(CORE) -lasound -lpthread -lm

# After `make device`: interpreter, libraries, symbol versions (needs readelf).
elf-report:
	sh tools/elf_report.sh $(OUT)

clean:
	rm -f tests/test_decode tests/render_ui tests/test_tags tests/test_lyrics tests/test_playlist tests/test_jpeg tests/test_eq tests/test_autoeq tests/test_crossfeed tests/test_tempo tests/test_bookmark tests/test_serial tests/test_smartpl tests/test_vis tests/test_drivers_tools tests/test_modem tests/test_cue tests/test_toolbox tests/test_netdiag tests/test_sysinfo tests/test_remote tests/test_usbplug tests/test_btdac tests/test_ducky tests/test_hidkbd tests/test_cast build/player build/player.v1
