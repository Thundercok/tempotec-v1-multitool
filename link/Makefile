CC ?= cc
CFLAGS ?= -std=c99 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -O2

test: build/test_link
	./build/test_link

build/test_link: link.c link.h tests/test_link.c
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ link.c tests/test_link.c

clean:
	rm -rf build

.PHONY: test clean
