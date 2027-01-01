# engine-libs.mk - says what libregnum's static library has to be linked with
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later
#
#   make -s -C deps/libregnum/examples -f ../../../build-aux/engine-libs.mk
#
# The engine knows that from its own config.mk, with what it found on this machine.

include ../config.mk

.DEFAULT_GOAL := engine-libs
.PHONY: engine-libs
engine-libs:
	@echo $(DEP_LIBS) $(PLATFORM_LIBS) $(FFMPEG_LIBS)
