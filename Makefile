# Canonical entry point. `make test` runs every deterministic host-side suite:
# player (unit, decoder, tags, UI render, ELF tool, bt-dac script), link, fetch,
# firmware tools, the Mac tools v1agent and v1drop (of v1wifi only the server
# tests; its sync tests need docker and are run by hand). Needs: cc, make,
# python3 (+ Pillow), ffmpeg, lame, readelf (Docker instead on macOS);
# unsquashfs/mksquashfs optional (that case is skipped).
# Nothing here touches a V1 or cross-compiles; see docs/build.md.
.PHONY: test check check-san test-player test-link test-fetch test-firmware test-agent test-v1drop clean

test: test-player test-link test-fetch test-firmware test-agent test-v1drop

check:
	$(MAKE) -C player check

test-player:
	$(MAKE) -C player test

test-link:
	$(MAKE) -C link test

test-fetch:
	$(MAKE) -C fetch test

test-agent:
	python3 host/v1agent/test_v1agent.py

test-v1drop:
	python3 host/v1drop/test_v1drop.py
	python3 host/v1drop/test_v1wifi.py ServerTest

test-firmware:
	sh firmware/tests/test_launcher.sh
	sh firmware/tests/test_player_launcher.sh
	sh firmware/tests/test_wifi_scripts.sh
	sh firmware/tests/test_os_scripts.sh
	sh firmware/tests/test_v1_usbdac.sh
	sh firmware/tests/test_v1_find.sh
	python3 firmware/tests/test_upt_pack.py

# Player unit tests again under ASan + UBSan (copy in player/build/san).
check-san:
	$(MAKE) -C player check-san

clean:
	$(MAKE) -C player clean
	$(MAKE) -C link clean
