# Canonical entry point. `make test` runs every deterministic host-side suite:
# player (unit, decoder, tags, UI render, ELF tool, bt-dac script), link, fetch.
# Needs: cc, make, python3, ffmpeg, lame, readelf (Docker instead on macOS).
# Nothing here touches a V1 or cross-compiles; see docs/build.md.
.PHONY: test check test-player test-link test-fetch clean

test: test-player test-link test-fetch

check:
	$(MAKE) -C player check

test-player:
	$(MAKE) -C player test

test-link:
	$(MAKE) -C link test

test-fetch:
	$(MAKE) -C fetch test

clean:
	$(MAKE) -C player clean
	$(MAKE) -C link clean
