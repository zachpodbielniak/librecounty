# config.mk - librecounty build configuration
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later

PROJECT_NAME  := librecounty

VERSION_MAJOR := 0
VERSION_MINOR := 6
VERSION_MICRO := 0
VERSION       := $(VERSION_MAJOR).$(VERSION_MINOR).$(VERSION_MICRO)

CC         := gcc
AR         := ar
PKG_CONFIG := pkg-config
PREFIX     ?= /usr/local
BINDIR     ?= $(PREFIX)/bin
DATADIR    ?= $(PREFIX)/share

# DEBUG=1: symbols and no optimisation; ASAN=1: address and undefined behaviour sanitizers
DEBUG ?= 0
ASAN  ?= 0

ifeq ($(DEBUG),1)
    BUILD_TYPE := debug
    OPT_CFLAGS := -O0 -g3
else
    BUILD_TYPE := release
    OPT_CFLAGS := -O2 -g
endif
ifeq ($(ASAN),1)
    BUILD_TYPE  := $(BUILD_TYPE)-asan
    OPT_CFLAGS  += -fsanitize=address,undefined -fno-omit-frame-pointer
    SAN_LDFLAGS := -fsanitize=address,undefined
endif

BUILDDIR := build/$(BUILD_TYPE)
OBJDIR   := $(BUILDDIR)/obj

# --- dependencies ----------------------------------------------------------

LRG_DIR    := deps/libregnum
LRG_LIBDIR := $(LRG_DIR)/build/release/lib
LRG_LIB    := $(LRG_LIBDIR)/liblibregnum.a
GRL_DIR    := $(LRG_DIR)/deps/graylib

# yaml-glib is part of libregnum's library already; its own checkout gives the
# headers.  Both are the same commit: `make check-deps` says so when they are not.
YAML_DIR := deps/yaml-glib

PKGS := glib-2.0 gobject-2.0 gio-2.0 json-glib-1.0 libdex-1

# What Fedora calls all that libregnum and this game need to be built
FEDORA_PACKAGES := gcc make pkgconf-pkg-config glib2-devel gobject-introspection-devel \
	json-glib-devel libyaml-devel libdex-devel libsoup3-devel mesa-libGL-devel \
	mesa-libEGL-devel libglvnd-devel wayland-devel libxkbcommon-devel libX11-devel \
	libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel sqlite-devel \
	libpq-devel openssl-devel zlib-ng-compat-devel readline-devel

# --- flags -----------------------------------------------------------------

WARN_CFLAGS := -Wall -Wextra -Werror -Wformat=2 -Wformat-security -Wnull-dereference \
	-Wstrict-prototypes -Wmissing-prototypes -Wold-style-definition -Wdeclaration-after-statement

# raylib returns C99 bools; gnu89 has none without this header
CFLAGS_ALL := -std=gnu89 -include stdbool.h $(WARN_CFLAGS) $(OPT_CFLAGS) -fPIC -pthread -MMD -MP \
	-DLCY_VERSION_STRING=\"$(VERSION)\" -DLCY_DATADIR=\"$(DATADIR)/librecounty\" -DG_LOG_DOMAIN=\"librecounty\" \
	-Isrc -isystem $(LRG_DIR)/src -isystem $(GRL_DIR)/src \
	-isystem $(GRL_DIR)/deps/raylib/src -isystem $(YAML_DIR)/src \
	$(shell $(PKG_CONFIG) --cflags $(PKGS)) $(CFLAGS)

# The engine is part of the program, as in its own examples; system libraries are not.
# raylib's inline mathematics is in both, hence the first flag.
LRG_LIBS    := $(shell $(MAKE) -s --no-print-directory -C $(LRG_DIR)/examples -f $(CURDIR)/build-aux/engine-libs.mk 2>/dev/null)
LDFLAGS_ALL := $(SAN_LDFLAGS) $(LDFLAGS)
LIBS_ALL    := -Wl,--allow-multiple-definition $(LRG_LIB) $(LRG_LIBS) $(shell $(PKG_CONFIG) --libs $(PKGS)) -lm
