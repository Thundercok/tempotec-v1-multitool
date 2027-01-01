# V1 standalone player.
#
#   make check           compile + unit tests (fast; no ffmpeg or Docker)
#   make test            everything deterministic on the host: check + decoder,
#                        tags, UI render, ELF tool and bt-dac script tests
#   make check-san       make check under ASan + UBSan (build/san)
#   make device          V1 binary: build/player (uses CC for the MIPS toolchain)
#   make elf-report      ELF report of $(OUT); fails above GLIBC_2.22
#
# Device build with the glibc 2.22 toolchain (tools/toolchain/, docs/build.md):
#   make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1

CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -std=gnu99
# The V1 uses an ELF toolchain. Let its linker drop unused functions/data.
DEVICE_SECTION_FLAGS ?= -ffunction-sections -fdata-sections
DEVICE_LDFLAGS ?= -Wl,--gc-sections
# 64-bit file offsets: stat and fopen fail on files over 2 GiB otherwise
# (32-bit V1; a 2.5 GB FLAC was missing from the library).
CPPFLAGS += -Isrc -Ithird_party -D_FILE_OFFSET_BITS=64
OUT     ?= build/player

CORE = src/decode.c src/vendor_impl.c src/font_data.c src/gfx.c src/input.c \
       src/audio.c src/fold.c src/plays.c src/ratings.c src/library.c src/engine.c src/feed.c src/pcm.c src/resample.c src/battlog.c src/faults.c src/eq.c src/autoeq.c src/crossfeed.c src/tempo.c src/bookmark.c src/vis.c src/settings.c src/tags.c src/lyrics.c src/playlist.c src/cue.c src/backlight.c \
       src/index.c src/cover.c src/jpeg.c src/png.c src/v1_display.c src/v1_dac.c src/usbdac.c src/roomctl.c src/room_ui.c src/netaddr.c src/rewind.c src/keysafe.c src/usbkey.c src/p256.c src/ctap.c src/passkey.c src/guest.c src/lab_ui.c src/air.c src/air_ui.c src/safe.c src/recover.c src/deck.c src/deck_ui.c src/snoop.c src/snoop_ui.c src/wifi_ui.c \
       src/modem.c src/toolbox.c src/netdiag.c src/sysinfo.c src/serial_ui.c src/smartpl.c src/remote.c src/usbplug.c src/musicsync.c src/usb_inspector.c src/btdac.c src/bthp.c src/ducky.c src/hidkbd.c src/hidctl.c src/cast.c src/blescan.c src/ble_ui.c src/chime.c src/prof_ui.c src/breach.c src/breach_ui.c src/maclink.c src/mac_ui.c src/tagwatch.c src/tag_ui.c src/icons.c \
       src/wifiradar.c src/usbfp.c src/blackbox.c src/fieldlog.c src/diag.c src/ui.c src/dyneq.c src/loudness.c src/fileops.c

.PHONY: boot test test-drivers check check-san check-32 check-lists check-deps check-elf device hidserver uacpump elf-report clean render check-bt-dac

# Render music screens on the host without opening a device.
PREVIEW_BIN ?= /tmp/v1-listening-preview
.PHONY: preview-listening
preview-listening: tools/listening_preview.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $(PREVIEW_BIN) tools/listening_preview.c $(CORE) -lm -lpthread

# Host: the same code with the device parts stubbed out.
tests/test_decode: tests/test_decode.c src/decode.c src/vendor_impl.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_decode.c src/decode.c src/vendor_impl.c -lm

tests/render_ui: tests/render_ui.c tests/sync_stub.h $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/render_ui.c $(CORE) -lm -lpthread

tests/test_eq: tests/test_eq.c src/eq.c src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_eq.c src/eq.c -lm

tests/test_ratings: tests/test_ratings.c src/ratings.c src/ratings.h src/settings.c src/settings.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_ratings.c src/ratings.c src/settings.c

tests/test_loudness: tests/test_loudness.c src/loudness.c src/loudness.h src/eq.c src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_loudness.c src/loudness.c src/eq.c -lm

tests/test_dyneq: tests/test_dyneq.c src/dyneq.c src/dyneq.h src/eq.c src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_dyneq.c src/dyneq.c src/eq.c -lm

tests/test_fileops: tests/test_fileops.c src/fileops.c src/fileops.h src/library.c src/fold.c src/settings.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_fileops.c src/fileops.c src/library.c src/fold.c src/settings.c

tests/test_autoeq: tests/test_autoeq.c src/autoeq.c src/eq.c src/autoeq.h src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_autoeq.c src/autoeq.c src/eq.c -lm

tests/test_crossfeed: tests/test_crossfeed.c src/crossfeed.c src/eq.c src/crossfeed.h src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_crossfeed.c src/crossfeed.c src/eq.c -lm

tests/test_feed: tests/test_feed.c src/feed.c src/pcm.c src/decode.c src/vendor_impl.c src/tags.c src/feed.h src/pcm.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_feed.c src/feed.c src/pcm.c src/decode.c src/vendor_impl.c src/tags.c -lm -lpthread

tests/test_tagwatch: tests/test_tagwatch.c src/tagwatch.c src/tagwatch.h src/blescan.c src/blescan.h src/audio.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_tagwatch.c src/tagwatch.c src/blescan.c -lpthread
tests/test_blescan: tests/test_blescan.c src/blescan.c src/blescan.h src/chime.c src/chime.h src/audio.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_blescan.c src/blescan.c src/chime.c -lpthread -lm

DIAG_SRC = src/wifiradar.c src/usbfp.c src/blackbox.c src/fieldlog.c src/blescan.c src/sysinfo.c src/fold.c
tests/test_diag_engines: tests/test_diag_engines.c $(DIAG_SRC) $(DIAG_SRC:.c=.h) src/wifi_ui.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_diag_engines.c $(DIAG_SRC) -lpthread -lm

# The whole of diag.c against a made-up /sys and /proc. The Wi-Fi list it reads
# draws screens too, hence CORE.
tests/test_diag: tests/test_diag.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_diag.c $(CORE) -lm -lpthread

tests/test_mac_report: tests/test_mac_report.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_mac_report.c $(CORE) -lm -lpthread

tests/test_breach: tests/test_breach.c src/breach.c src/breach.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_breach.c src/breach.c -lm

tests/test_maclink: tests/test_maclink.c src/maclink.c src/maclink.h src/breach_ui.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_maclink.c src/maclink.c

# The break-in's own screens: make tests/render_breach && tests/render_breach DIR
tests/render_breach: tests/render_breach.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/render_breach.c $(CORE) -lm -lpthread

tests/test_battlog: tests/test_battlog.c src/battlog.c src/battlog.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_battlog.c src/battlog.c

tests/test_resample: tests/test_resample.c src/resample.c src/resample.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_resample.c src/resample.c -lm

tests/test_vis: tests/test_vis.c src/vis.c src/eq.c src/vis.h src/eq.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_vis.c src/vis.c src/eq.c -lm -lpthread

tests/test_tags: tests/test_tags.c src/tags.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_tags.c src/tags.c

tests/test_lyrics: tests/test_lyrics.c src/lyrics.c src/tags.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_lyrics.c src/lyrics.c src/tags.c

tests/test_playlist: tests/test_playlist.c src/playlist.c src/library.c src/fold.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_playlist.c src/playlist.c src/library.c src/fold.c

tests/test_plays: tests/test_plays.c src/plays.c src/plays.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_plays.c src/plays.c

tests/test_fold: tests/test_fold.c src/fold.c src/fold.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_fold.c src/fold.c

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

tests/test_musicsync: tests/test_musicsync.c src/musicsync.c src/musicsync.h src/usbplug.c src/usbplug.h tests/sync_stub.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_musicsync.c src/musicsync.c src/usbplug.c

tests/test_usb_inspector: tests/test_usb_inspector.c src/usb_inspector.c src/usb_inspector.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_usb_inspector.c src/usb_inspector.c

tests/test_bthp: tests/test_bthp.c src/bthp.c src/bthp.h src/btdac.c src/btdac.h tests/bthp_stub.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_bthp.c src/bthp.c src/btdac.c

tests/test_btdac: tests/test_btdac.c src/btdac.c src/btdac.h tests/bthp_stub.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_btdac.c src/btdac.c

tests/test_roomctl: tests/test_roomctl.c src/roomctl.c src/roomctl.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_roomctl.c src/roomctl.c -lpthread

tests/test_throw: tests/test_throw.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_throw.c $(CORE) -lm -lpthread

tests/test_keysafe: tests/test_keysafe.c src/keysafe.c src/keysafe.h src/toolbox.c src/ducky.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_keysafe.c src/keysafe.c src/toolbox.c src/ducky.c -lm

tests/test_p256: tests/test_p256.c src/p256.c src/p256.h src/keysafe.c src/toolbox.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_p256.c src/p256.c src/keysafe.c src/toolbox.c src/ducky.c -lm

tests/test_ctap: tests/test_ctap.c src/ctap.c src/ctap.h src/p256.c src/keysafe.c src/toolbox.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_ctap.c src/ctap.c src/p256.c src/keysafe.c src/toolbox.c src/ducky.c -lm

tests/test_passkey: tests/test_passkey.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_passkey.c $(filter-out src/passkey.c,$(CORE)) -lm -lpthread

tests/test_guest: tests/test_guest.c src/guest.c src/guest.h src/proc.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_guest.c src/guest.c

tests/test_air: tests/test_air.c src/air.c src/air.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_air.c src/air.c

tests/test_usbkey: tests/test_usbkey.c src/usbkey.c src/usbkey.h src/hidkbd.c src/keysafe.c src/proc.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -DPLAYER_DEVICE -c -o tests/usbkey_hidkbd.o src/hidkbd.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_usbkey.c tests/usbkey_hidkbd.o src/keysafe.c src/toolbox.c src/ducky.c -lpthread -lm
	rm -f tests/usbkey_hidkbd.o

tests/test_recover: tests/test_recover.c src/recover.c src/recover.h src/toolbox.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_recover.c src/recover.c src/toolbox.c -lpthread -lm

tests/test_deck: tests/test_deck.c src/deck.c src/deck.h src/proc.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_deck.c src/deck.c -lpthread

tests/test_snoop: tests/test_snoop.c src/snoop.c src/snoop.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_snoop.c src/snoop.c

tests/test_netaddr: tests/test_netaddr.c src/netaddr.c src/netaddr.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_netaddr.c src/netaddr.c

tests/test_rewind: tests/test_rewind.c src/rewind.c src/rewind.h src/pcm.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_rewind.c src/rewind.c src/pcm.c -lpthread -lm

tests/test_usbdac: tests/test_usbdac.c src/usbdac.c src/rewind.c src/usbdac.h src/audio.h src/engine.h src/proc.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_usbdac.c src/rewind.c src/pcm.c -lpthread -lm

tests/test_input: tests/test_input.c src/input.c src/input.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_input.c src/input.c

tests/test_proc: tests/test_proc.c src/proc.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_proc.c

tests/test_toolbox: tests/test_toolbox.c src/toolbox.c src/toolbox.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_toolbox.c src/toolbox.c -lm

# Host build of main.c, for the start-up checks in tests/run_main.sh.
tests/player_host: src/main.c $(CORE)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ src/main.c $(CORE) -lm -lpthread

tests/test_netdiag: tests/test_netdiag.c src/netdiag.c src/netdiag.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_netdiag.c src/netdiag.c

tests/test_sysinfo: tests/test_sysinfo.c src/sysinfo.c src/fold.c src/sysinfo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_sysinfo.c src/sysinfo.c src/fold.c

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

tests/test_hidctl: tests/test_hidctl.c src/hidctl.c src/ducky.c src/hidctl.h src/ducky.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_hidctl.c src/hidctl.c src/ducky.c -lm

HIDSERVER_SRC = src/hidserver.c src/hidrelay.c src/hidctl.c src/hidkbd.c src/ducky.c

tests/test_hidrelay: tests/test_hidrelay.c src/hidrelay.c src/hidctl.c src/hidkbd.c src/ducky.c src/hidrelay.h src/hidctl.h src/hidkbd.h src/ducky.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_hidrelay.c src/hidrelay.c src/hidctl.c src/hidkbd.c src/ducky.c -lm

# Host build of the Wi-Fi HID server, so `make check` compiles it (sockets,
# arg parsing). It writes to nothing real off-device; it is built, not run.
tests/hidserver_host: $(HIDSERVER_SRC) src/hidrelay.h src/hidctl.h src/hidkbd.h src/ducky.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(HIDSERVER_SRC) -lm

# Every host unit test that runs on its own (exit status = result). Add a new
# test_*.c here once; check, test and clean all use this list, and
# check-lists fails if a tests/test_*.c is missing from it or from .gitignore.
UNIT_TESTS = test_battlog test_blescan test_tagwatch test_eq test_feed test_resample test_autoeq test_crossfeed test_tempo test_bookmark \
       test_ratings test_loudness test_dyneq test_fileops \
       test_serial test_smartpl test_vis test_lyrics test_jpeg test_playlist test_fold test_plays \
       test_drivers_tools test_modem test_cue test_toolbox test_netdiag \
       test_sysinfo test_remote test_usbplug test_musicsync test_usb_inspector test_btdac test_bthp test_ducky \
       test_hidkbd test_hidctl test_hidrelay test_cast test_breach test_maclink test_diag_engines test_diag test_mac_report test_proc test_usbdac test_roomctl test_throw test_input test_netaddr test_rewind test_keysafe test_p256 test_ctap test_passkey test_guest test_air test_usbkey test_recover test_deck test_snoop
UNIT_BINS = $(addprefix tests/,$(UNIT_TESTS))
# Built by the shell tests below (they need ffmpeg and lame), or by render.
SCRIPT_BINS = tests/test_decode tests/render_ui tests/test_tags

test-drivers: tests/test_drivers_tools
	./tests/test_drivers_tools

# Fast: compile everything and run the unit tests (no ffmpeg, no Docker).
# tests/hidserver_host is compiled (not run) so the server can't rot.
check: check-lists $(SCRIPT_BINS) $(UNIT_BINS) tests/hidserver_host
	@set -e; for t in $(UNIT_BINS); do echo "./$$t"; ./$$t; done

# Complete deterministic host suite: `check`, then the decoder, tag, UI and
# ELF-tool checks, then the bt-dac script. Needs ffmpeg, lame, python3;
# check-elf and check-bt-dac need Docker on macOS. Nothing here needs a V1.
test: check-deps check
	sh tests/run_decode.sh
	sh tests/run_tags.sh
	sh tests/run_ui.sh
	sh tests/run_main.sh
	sh tests/test_v1_hid.sh
	sh tests/test_hidserver.sh
	$(MAKE) check-elf
	$(MAKE) check-bt-dac

# The shell tests need these; fail early with a clear message.
check-deps:
	@for c in ffmpeg lame python3; do \
	  command -v $$c >/dev/null 2>&1 || { echo "make test: '$$c' not found (needed for the decoder/tag/UI fixtures; see docs/build.md)" >&2; exit 1; }; \
	done
	@python3 -c 'import PIL' 2>/dev/null || { echo "make test: python3 module PIL not found (Pillow, needed by tests/raw_to_png.py; apt install python3-pil or pip install pillow)" >&2; exit 1; }

# A test source without a list entry or a .gitignore line is silently
# skipped or leaves a stray binary in git status.
check-lists:
	@set -e; for f in tests/test_*.c; do \
	  n=$$(basename $$f .c); \
	  case " $(UNIT_TESTS) test_decode test_tags " in *" $$n "*) ;; \
	    *) echo "check-lists: $$n is not in UNIT_TESTS" >&2; exit 1;; esac; \
	  grep -qx "tests/$$n" .gitignore || { echo "check-lists: tests/$$n is not in .gitignore" >&2; exit 1; }; \
	done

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

# `make check` again under AddressSanitizer and UndefinedBehaviorSanitizer,
# in a copy (build/san) so the normal test binaries are left alone. Catches
# overflows that a plain build only shows as wrong pixels or sound.
SAN_FLAGS = -O1 -g -Wall -Wextra -std=gnu99 -fsanitize=address,undefined \
            -fno-omit-frame-pointer -fno-sanitize-recover=undefined
# The unit tests built for 32-bit x86 (the V1 is 32-bit MIPS: 32-bit size_t
# and long), plain and under ASan/UBSan. Needs gcc-multilib.
check-32:
	rm -rf build/m32
	mkdir -p build/m32
	cp -R Makefile .gitignore src tests third_party build/m32/
	$(MAKE) -C build/m32 check CC="$(CC) -m32"
	$(MAKE) -C build/m32 check-san CC="$(CC) -m32"

check-san:
	rm -rf build/san
	mkdir -p build/san
	cp -R Makefile .gitignore src tests third_party build/san/
	$(MAKE) -C build/san check CFLAGS="$(SAN_FLAGS)"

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
# The start-up's picture and line (firmware/os/v1-boot.c), for the image of our OS.
boot:
	mkdir -p build
	$(CC) -Os -Wall -Wextra -std=gnu99 -s -o build/v1-boot.v1 ../firmware/os/v1-boot.c

device:
	mkdir -p $(dir $(OUT))
	$(CC) $(CFLAGS) $(DEVICE_SECTION_FLAGS) -DPLAYER_DEVICE -DPLAYER_ALSA $(CPPFLAGS) -o $(OUT) \
	    src/main.c $(CORE) $(DEVICE_LDFLAGS) -lasound -lpthread -lm

# V1: the Wi-Fi HID keyboard server (standalone daemon, not part of the player).
# Build it with the same MIPS toolchain:
#   make hidserver CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc
hidserver:
	mkdir -p build
	$(CC) $(CFLAGS) -DPLAYER_DEVICE $(CPPFLAGS) -o build/hidserver $(HIDSERVER_SRC)

# V1: USB DAC stage 1, /dev/uac_sa to the DAC (standalone; firmware/tools/device/v1-usbdac).
#   make uacpump CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc
uacpump:
	mkdir -p build
	$(CC) $(CFLAGS) -DPLAYER_DEVICE -DPLAYER_ALSA $(CPPFLAGS) -o build/uacpump \
	    src/uacpump.c src/audio.c src/pcm.c src/resample.c -lasound -lpthread -lm

# After `make device`: interpreter, libraries, symbol versions (needs readelf).
elf-report:
	sh tools/elf_report.sh $(OUT)

clean:
	rm -f $(SCRIPT_BINS) $(UNIT_BINS) tests/player_host tests/hidserver_host build/player build/player.v1 build/hidserver build/uacpump
