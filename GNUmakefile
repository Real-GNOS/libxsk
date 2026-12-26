# Convenience wrapper around CMake, so `make`, `make install` and `make test`
# behave the way people expect in a checkout. CMake remains the source of truth:
# every target here just calls it.
#
# This file is named GNUmakefile on purpose. GNU make reads it before Makefile,
# and CMake never generates that name, so a stray `cmake .` cannot replace it.
#
#   make                     configure (if needed) and build
#   make install             install to $(PREFIX), default ~/.local
#   make test                run the self-tests
#   make CMAKE_FLAGS=...     pass extra -D options to the configure step
#
# The build tree is where the libraries land (libxsk.a in $(BUILD_DIR), libxjgui.a
# in the toolkit's own build tree), which is what a hand-written link line needs
# via -L.

BUILD_DIR ?= build
PREFIX ?= $(HOME)/.local
CMAKE ?= cmake
CMAKE_FLAGS ?=

.PHONY: all configure install test clean

all: configure
	@$(MAKE) --no-print-directory -C $(BUILD_DIR)

configure:
	@test -f $(BUILD_DIR)/CMakeCache.txt || \
		$(CMAKE) -S . -B $(BUILD_DIR) $(CMAKE_FLAGS)

install: all
	@$(CMAKE) --install $(BUILD_DIR) --prefix $(PREFIX)

test: all
	@$(MAKE) --no-print-directory -C $(BUILD_DIR) test

clean:
	@rm -rf $(BUILD_DIR)
