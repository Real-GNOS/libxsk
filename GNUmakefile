# Convenience wrapper around CMake, so `make`, `make install` and `make test`
# behave the way people expect in a checkout. CMake remains the source of truth:
# every target here just calls it.
#
# This file is named GNUmakefile on purpose. GNU make reads it before Makefile,
# and CMake never generates that name, so a stray `cmake .` cannot replace it.
#
#   make                                  configure and build
#   make install                          install to $(PREFIX), default /usr/local
#   make test                             run the self-tests
#
# Configure options are make variables, not -D flags. `make -DXSK_XJGUI_DIR=…` is
# a *make* option and dies with "不适用的选项 -- D"; write it without the -D:
#
#   make XSK_XJGUI_DIR=../OpenGlass
#   make XSK_XJGUI_DIR=../OpenGlass XSK_XJ380_DIR=../XJ380
#   make CMAKE_FLAGS="-DXSK_XJGUI_DIR=../OpenGlass"     # also accepted
#
# The build tree is where the archives land: libxsk.a in $(BUILD_DIR), libxjgui.a
# in $(BUILD_DIR)/_xjgui. A hand-written link line reaches them with -L.

BUILD_DIR ?= build
PREFIX ?= /usr/local
CMAKE ?= cmake
CMAKE_FLAGS ?=

# Forwarded to CMake when set on the command line, so `make XSK_XJGUI_DIR=…`
# works instead of forcing people to learn CMAKE_FLAGS.
XSK_XJGUI_DIR ?=
XSK_XJ380_DIR ?=
XSK_BUILD_TESTS ?=
XSK_BUILD_DEMOS ?=

DEFS := $(if $(XSK_XJGUI_DIR),-DXSK_XJGUI_DIR=$(XSK_XJGUI_DIR)) \
        $(if $(XSK_XJ380_DIR),-DXSK_XJ380_DIR=$(XSK_XJ380_DIR)) \
        $(if $(XSK_BUILD_TESTS),-DXSK_BUILD_TESTS=$(XSK_BUILD_TESTS)) \
        $(if $(XSK_BUILD_DEMOS),-DXSK_BUILD_DEMOS=$(XSK_BUILD_DEMOS))

.PHONY: all configure install test clean

all: configure
	@$(MAKE) --no-print-directory -C $(BUILD_DIR)

# Always re-run: CMake caches, so this costs a fraction of a second and means a
# changed XSK_XJGUI_DIR takes effect instead of being silently ignored.
configure:
	@$(CMAKE) -S . -B $(BUILD_DIR) $(DEFS) $(CMAKE_FLAGS) >/dev/null || \
		(echo "--- configure failed, re-running verbosely:"; \
		 $(CMAKE) -S . -B $(BUILD_DIR) $(DEFS) $(CMAKE_FLAGS); exit 1)

# Installs whatever this build configured: libxsk.a, its headers and xsk.pc, plus
# libxjgui.a and xjgui.pc when XJGUI was built from XSK_XJGUI_DIR. Both archives
# must reach the prefix — a lone libxsk.a leaves every `xjgui::` symbol undefined
# at the consumer's link step, and the message points at the wrong repository.
install: all
	@$(CMAKE) --install $(BUILD_DIR) --prefix $(PREFIX)

test: all
	@$(MAKE) --no-print-directory -C $(BUILD_DIR) test

clean:
	@rm -rf $(BUILD_DIR)
