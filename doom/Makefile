# make host      build/v1doom_host, for tests/run_host.sh
# make check     the parts without Doom
# make device    build/doom.v1 (CC=mipsel-linux-gnu-gcc, in the v1-toolchain container)
D = build/doomgeneric/doomgeneric
UP = $(shell sed -n 's/^SRC_DOOM = //p' $(D)/Makefile)
SRC = $(filter-out $(D)/doomgeneric_xlib.c,$(addprefix $(D)/,$(UP:.o=.c)))
OUR = src/main.c src/blit.c src/touch.c src/pad.c src/mix.c src/snd.c
OPT ?= -O2
CPP = -DNORMALUNIX -DLINUX -DSNDSERV -D_DEFAULT_SOURCE -DFEATURE_SOUND -DCMAP256 -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 \
      -D_FILE_OFFSET_BITS=64 -Icompat -Isrc -I$(D)
CFLAGS += $(OPT) -std=gnu99

obj_host = $(patsubst %.c,build/host/%.o,$(notdir $(SRC) $(OUR) plat_host.c))
obj_v1 = $(patsubst %.c,build/v1/%.o,$(notdir $(SRC) $(OUR) plat_v1.c))
host: $(obj_host)
	$(CC) -o build/v1doom_host $(obj_host) -lm -lpthread
device: $(obj_v1)
	$(CC) -o build/doom.v1 $(obj_v1) -lasound -lm -lpthread
	$(CC:gcc=strip) build/doom.v1
build/host/%.o build/v1/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -Wextra $(CPP) -c -o $@ $<
build/host/%.o build/v1/%.o: $(D)/%.c
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) -w $(CPP) -c -o $@ $<
check:
	@mkdir -p build
	$(CC) -O2 -Wall -Wextra -std=gnu99 -Isrc -I$(D) -o build/test_doom tests/test_doom.c src/blit.c src/touch.c src/pad.c src/mix.c -lpthread
	./build/test_doom
clean:
	rm -rf build/host build/v1 build/v1doom_host build/doom.v1 build/test_doom
.PHONY: host device check clean
