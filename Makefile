# Makefile - librecounty
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later
#
#   make          the game (and libregnum, the first time)
#   make tests    builds and runs all tests
#   make run      plays it
#   make voices   speaks lines that have no recording yet (docs/systems/people.org)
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
.PHONY: all tests test run deps check-deps print-deps show-config install clean help tools venv voices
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
	@# each case is a run of its own, some of them side by side; xargs fails when one does
	@for t in $(TEST_BIN); do for c in $$($$t -l | sed -n "s|^\# /|/|p"); do echo "$$t $$c"; done; done | \
	xargs -P 6 -L 1 sh -c 'n=$$(echo "$$1" | tr / _); LRG_EXTERNAL_EDITOR=none "$$0" -q -p "$$1" > "$$0$$n.log" 2>&1 && echo "  ok      $$1" || { echo "  FAILED  $$1"; tail -5 "$$0$$n.log"; exit 1; }'
	@echo "all tests passed"

test: tests

# what makes data, and is not needed to play
tools: $(BUILDDIR)/tools/obj-to-rmesh

# What people say: only for who changes a line.  Python 3.11 and some 5 GB of models, below build/
VOICES_ENV := build/voices-venv
venv: $(VOICES_ENV)/.done

$(VOICES_ENV)/.done: tools/voices.requirements.txt
	uv venv --python 3.11 $(VOICES_ENV)
	VIRTUAL_ENV=$(VOICES_ENV) uv pip install --extra-index-url https://download.pytorch.org/whl/cpu --index-strategy unsafe-best-match -r $<
	touch $@

voices: venv
	HF_HOME=build/voices-models HF_HUB_DISABLE_TELEMETRY=1 $(VOICES_ENV)/bin/python tools/make-voices.py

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
