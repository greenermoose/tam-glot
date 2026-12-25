LUA ?= lua
TIMING ?= 1
export TIMING

MAKE_TIMER  := $(if $(wildcard $(CURDIR)/tools/make-timer.lua),$(LUA) $(CURDIR)/tools/make-timer.lua,)
RUN_SESSION  = $(if $(MAKE_TIMER),$(MAKE_TIMER) session,)
RUN_STAGE    = $(if $(MAKE_TIMER),$(MAKE_TIMER) run,sh -c 'shift; exec "$$@"' _)
RUN_EACH     = $(if $(MAKE_TIMER),$(MAKE_TIMER) each,sh -c 'shift; for c; do sh -c "$$c" || exit 1; done' _)
# Build stages use every CPU, or share the jobs of an outer "make -j".
JOBS        ?= $(shell nproc)
PAR          = $(if $(findstring jobserver,$(MAKEFLAGS)),,-j$(JOBS))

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

all:
	+@$(RUN_SESSION) "tam-glot: all" $(MAKE) --no-print-directory _all

_all:
	+@$(RUN_STAGE) "Build tam-glot" $(MAKE) $(PAR) --no-print-directory $(B)/tam-glot

$(B)/tam-glot: $(OBJECTS) $(TAM)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(TAM)

$(B)/%.o: %.c VERSION
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

test:
	+@$(RUN_SESSION) "tam-glot: test" $(MAKE) --no-print-directory _test

_test:
	+@$(RUN_STAGE) "Build tam-glot" $(MAKE) $(PAR) --no-print-directory $(B)/tam-glot
	@$(RUN_STAGE) "Test suite" env LUA="$(LUA)" sh tests/check.sh $(B)/tam-glot

sanitize:
	+@$(RUN_SESSION) "tam-glot: sanitize" $(MAKE) --no-print-directory _sanitize

_sanitize:
	+@$(MAKE) --no-print-directory B=build/sanitize CFLAGS='-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' LDFLAGS='-fsanitize=address,undefined -no-pie' _test

install:
	+@$(RUN_SESSION) "tam-glot: install" $(MAKE) --no-print-directory _install

_install:
	+@$(RUN_STAGE) "Build tam-glot" $(MAKE) $(PAR) --no-print-directory $(B)/tam-glot
	@$(RUN_STAGE) "Install tam-glot" install -Dm755 $(B)/tam-glot "$(DESTDIR)$(PREFIX)/bin/tam-glot"

uninstall:
	+@$(RUN_SESSION) "tam-glot: uninstall" $(MAKE) --no-print-directory _uninstall

_uninstall:
	@$(RUN_STAGE) "Uninstall tam-glot" rm -f "$(DESTDIR)$(PREFIX)/bin/tam-glot"

clean:
	+@$(RUN_SESSION) "tam-glot: clean" $(MAKE) --no-print-directory _clean

_clean:
	@$(RUN_STAGE) "Remove build output" rm -rf "$(B)"

.PHONY: all _all test _test sanitize _sanitize install _install uninstall _uninstall clean _clean
-include $(OBJECTS:.o=.d)

$(B)/src/fonts.o: src/fonts.S $(wildcard vendor/fonts/*.ttf)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) -c $< -o $@
