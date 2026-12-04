LUAJIT ?= luajit
PREFIX ?= $(HOME)/.local
LIBTAM_PREFIX ?= $(HOME)/.local
B ?= build
VERSION := $(shell cat VERSION)
CC ?= cc
CFLAGS ?= -O2 -g
override CPPFLAGS += -Iinclude -I$(LIBTAM_PREFIX)/include -Ivendor/miniz \
	-Ivendor/yxml -Ivendor/stb -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64 \
	-DGLOT_VERSION='"$(VERSION)"'
override CFLAGS += -std=c17 -Wall -Wextra -Wpedantic -Wshadow -MMD -MP
TAM := $(LIBTAM_PREFIX)/lib/libtam.a
SOURCES := $(wildcard src/*.c) $(wildcard vendor/miniz/*.c) $(wildcard vendor/yxml/*.c)
OBJECTS := $(SOURCES:%.c=$(B)/%.o) $(B)/src/fonts.o

all: $(B)/tam-glot

$(B)/tam-glot: $(OBJECTS) $(TAM)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(TAM)

$(B)/%.o: %.c VERSION
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

test: all
	LUAJIT="$(LUAJIT)" sh tests/check.sh $(B)/tam-glot

sanitize:
	$(MAKE) B=build/sanitize CFLAGS='-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' LDFLAGS='-fsanitize=address,undefined -no-pie' test

install: all
	install -Dm755 $(B)/tam-glot "$(DESTDIR)$(PREFIX)/bin/tam-glot"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/tam-glot"

clean:
	rm -rf "$(B)"

.PHONY: all test sanitize install uninstall clean
-include $(OBJECTS:.o=.d)

$(B)/src/fonts.o: src/fonts.S $(wildcard vendor/fonts/*.ttf)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) -c $< -o $@
