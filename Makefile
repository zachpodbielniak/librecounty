# Makefile - librecounty
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later
#
#   make          the game (and libregnum, the first time)
#   make tests    builds and runs all tests
#   make run      plays it
#   make deps     fetches and builds libregnum again
#   make check-deps, print-deps, show-config, install, clean

include config.mk

SOURCES  := $(filter-out src/main.c,$(wildcard src/*.c))
OBJECTS  := $(SOURCES:src/%.c=$(OBJDIR)/%.o)
GAME_LIB := $(BUILDDIR)/liblibrecounty.a
GAME     := $(BUILDDIR)/librecounty
TEST_SRC := $(wildcard tests/test-*.c)
TEST_BIN := $(TEST_SRC:tests/%.c=$(BUILDDIR)/tests/%)

.DEFAULT_GOAL := all
.PHONY: all tests test run deps check-deps print-deps show-config install clean help
.SECONDARY:

all: $(GAME)

include rules.mk

$(GAME_LIB): $(OBJECTS)
	@echo "  AR      $@"
	@$(AR) rcs $@ $^

$(GAME): $(OBJDIR)/main.o $(GAME_LIB) $(LRG_LIB)
	@echo "  LINK    $@"
	@$(CC) $(LDFLAGS_ALL) -o $@ $(filter-out $(LRG_LIB),$^) $(LIBS_ALL)

# --- dependencies ----------------------------------------------------------

# Only when it is not there: whoever works on the engine says `make deps`
$(LRG_LIB):
	@$(MAKE) deps

deps:
	git submodule update --init --recursive
	$(MAKE) -C $(LRG_DIR)

check-deps:
	@for p in $(PKGS); do $(PKG_CONFIG) --exists $$p && echo "ok       $$p" || { echo "missing  $$p"; bad=1; }; done; \
	a=$$(git -C $(YAML_DIR) rev-parse HEAD); b=$$(git -C $(LRG_DIR)/deps/yaml-glib rev-parse HEAD); \
	[ "$$a" = "$$b" ] && echo "ok       yaml-glib is that of libregnum" || { echo "differs  yaml-glib: $$a here, $$b in libregnum"; bad=1; }; \
	[ -z "$$bad" ]

print-deps:
	@echo $(FEDORA_PACKAGES)

show-config:
	@echo "$(PROJECT_NAME) $(VERSION), $(BUILD_TYPE), in $(BUILDDIR)"

# --- tests, install --------------------------------------------------------

tests: $(GAME) $(TEST_BIN)
	@# side by side, and each says what it has to say when it is done
	@for t in $(TEST_BIN); do ( LRG_EXTERNAL_EDITOR=none $$t -q > $$t.log 2>&1; echo $$? > $$t.status ) & done; wait; \
	bad=0; for t in $(TEST_BIN); do echo "  TEST    $$t"; cat $$t.log; [ "$$(cat $$t.status)" = 0 ] || { echo "FAILED  $$t"; bad=1; }; done; \
	[ $$bad = 0 ] && echo "all tests passed"

test: tests

run: $(GAME)
	$(GAME)

install: $(GAME)
	install -Dm755 $(GAME) $(DESTDIR)$(BINDIR)/librecounty
	mkdir -p $(DESTDIR)$(DATADIR)/librecounty
	cp -r data/. $(DESTDIR)$(DATADIR)/librecounty/

clean:
	rm -rf ./build

help:
	@sed -n 's/^#   //p' Makefile

-include $(wildcard $(OBJDIR)/*.d $(OBJDIR)/tests/*.d)
