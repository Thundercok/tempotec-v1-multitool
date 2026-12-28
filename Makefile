# Canonical entry point. `make test` runs every deterministic host-side suite:
# player (unit, decoder, tags, UI render, ELF tool, bt-dac script), link, fetch,
# firmware tools. Needs: cc, make, python3 (+ Pillow), ffmpeg, lame, readelf (Docker
# instead on macOS); unsquashfs/mksquashfs optional (that case is skipped).
# Nothing here touches a V1 or cross-compiles; see docs/build.md.
.PHONY: test check check-san test-player test-link test-fetch test-firmware test-agent clean

test: test-player test-link test-fetch test-firmware test-agent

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

test-firmware:
	sh firmware/tests/test_launcher.sh
	sh firmware/tests/test_player_launcher.sh
	sh firmware/tests/test_wifi_scripts.sh
	sh firmware/tests/test_os_scripts.sh
	sh firmware/tests/test_v1_usbdac.sh
	python3 firmware/tests/test_upt_pack.py

# Player unit tests again under ASan + UBSan (copy in player/build/san).
check-san:
	$(MAKE) -C player check-san

clean:
	$(MAKE) -C player clean
	$(MAKE) -C link clean
