# Builds codesign, xc-project-build, xc-sdk-gen, xc-unpack, productsign, pkgutil,
# pkgbuild, productbuild, csreq, notarytool, stapler, hdiutil, diskutil, actool,
# ibtool, plutil, PlistBuddy and ditto.
#
#   make                  builds all of them
#   make install          installs them into $(DESTDIR)$(PREFIX)/bin
#   make check            runs the tests of the tools, of common/ and of
#                         test-framework/
#   make check-incremental
#                         checks that make builds again what a change needs
#                         (common/tests/scripts/check-incremental.sh)
#   make clean
#
# ditto needs a POSIX system and is left out of a build for Windows. make
# install leaves ditto and ibtool out for macOS, where they would come before
# Apple's in PATH.
#
# Variables on the command line (CXX, CXXFLAGS, PREFIX, V=0, PCH=0,
# ENABLE_OPENSSL, ...) are passed on to the Makefiles of the tools.
#
# macho-run/ is separate and not built, tested or cleaned here. It has its own
# Makefile.

TOOLS = codesign xc-project-build xc-sdk-gen xc-unpack productsign pkgutil \
        pkgbuild productbuild csreq notarytool stapler hdiutil diskutil actool \
        ibtool plutil PlistBuddy $(if $(FOR_WINDOWS),,ditto)

# The libraries of common/ are built once, with the flags of the tools, before
# the tools start, so that make -j does not build them in several places. The
# tools find them again in common/obj/ (common/library.mk).
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
COMMON := $(ROOT)/common

include $(COMMON)/compiler.mk

V ?= 1
PREFIX ?= /usr/local
CXXFLAGS ?= -O2
FOR_WINDOWS := $(findstring mingw,$(TARGET_MACHINE))
FOR_MACOS := $(findstring apple,$(TARGET_MACHINE))
# Only the tools that use https need TLS, which may be downloaded.
TLS_GOALS = all codesign notarytool productsign pkgbuild productbuild \
  stapler common-lib install check
COMMON_MODULES = formats resources codesign \
  $(if $(or $(if $(MAKECMDGOALS),,1),$(filter $(TLS_GOALS),$(MAKECMDGOALS))),tls)
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
PCH ?= 1
COMMON_PCH = $(PCH)
include $(COMMON)/library.mk

# The include above already printed which crypto backend, TLS library and system
# libraries are used. The tools include the same files; keep them from repeating
# it.
export CRYPTO_QUIET = 1
export SYSLIB_QUIET = 1

.PHONY: all install check check-incremental clean common-lib bin-dir $(TOOLS)

all: $(TOOLS)
	$(TLS_NOTICE)

common-lib: $(COMMON_PCH_FILE) $(COMMON_LIBS)

$(TOOLS): common-lib
	$(MAKE) -C $@

# Each tool is installed by a target of its own, so that make -j installs them
# at the same time, after the libraries of common/ are built.
INSTALL_TOOLS = $(filter-out $(if $(FOR_MACOS),ditto ibtool),$(TOOLS))
INSTALLS = $(addprefix install-,$(INSTALL_TOOLS))

install: $(INSTALLS)
ifneq ($(FOR_MACOS),)
	@echo "ditto is not installed: it would come before Apple's ditto in" \
	  "PATH and lacks features of it (make -C ditto install)"
	@echo "ibtool is not installed: it would come before Apple's ibtool in" \
	  "PATH and compiles only some documents (make -C ibtool install)"
endif

# Made once: not every mkdir -p can run next to another one.
bin-dir:
	mkdir -p $(DESTDIR)$(PREFIX)/bin

$(INSTALLS): install-%: common-lib bin-dir
	$(MAKE) -C $* install

# With "make all install", a tool is installed after it was built, not while.
ifneq ($(filter all $(TOOLS),$(MAKECMDGOALS)),)
$(foreach t,$(INSTALL_TOOLS),$(eval install-$(t): | $(t)))
endif

# The make of a tool does not ask the compiler and pkg-config again for what
# this one knows (common/once.mk), and does not check the libraries that
# common-lib has just built (common/library.mk). Keep this below all calls of
# once.
$(call once_export,$(TOOLS) $(INSTALLS))
$(TOOLS) $(INSTALLS): export OSXCROSS_TOOLS_BUILT = $(COMMON_PCH_FILE) $(COMMON_LIBS)
$(TOOLS) $(INSTALLS): export OSXCROSS_TOOLS_BUILT_IN = $(ROOT)/$(patsubst install-%,%,$@)

check:
	$(MAKE) -C codesign check
	$(MAKE) -C xc-project-build check
	$(MAKE) -C xc-sdk-gen check
	$(MAKE) -C xc-unpack check
	$(MAKE) -C productsign check
	$(MAKE) -C pkgutil check
	$(MAKE) -C pkgbuild check
	$(MAKE) -C productbuild check
	$(MAKE) -C csreq check
	$(MAKE) -C notarytool check
	$(MAKE) -C stapler check
	$(MAKE) -C hdiutil check
	$(MAKE) -C diskutil check
	$(MAKE) -C actool check
	$(MAKE) -C ibtool check
	$(MAKE) -C plutil check
	$(MAKE) -C PlistBuddy check
ifeq ($(FOR_WINDOWS),)
	$(MAKE) -C ditto check
endif
	$(MAKE) -C common check
	$(MAKE) -C test-framework check

# Not part of check: it builds all tools several times.
check-incremental:
	CXX='$(CXX)' '$(COMMON)/tests/scripts/check-incremental.sh'

clean:
	$(MAKE) -C codesign clean
	$(MAKE) -C xc-project-build clean
	$(MAKE) -C xc-sdk-gen clean
	$(MAKE) -C xc-unpack clean
	$(MAKE) -C productsign clean
	$(MAKE) -C pkgutil clean
	$(MAKE) -C pkgbuild clean
	$(MAKE) -C productbuild clean
	$(MAKE) -C csreq clean
	$(MAKE) -C notarytool clean
	$(MAKE) -C stapler clean
	$(MAKE) -C hdiutil clean
	$(MAKE) -C diskutil clean
	$(MAKE) -C actool clean
	$(MAKE) -C ibtool clean
	$(MAKE) -C plutil clean
	$(MAKE) -C PlistBuddy clean
	$(MAKE) -C ditto clean
	$(MAKE) -C common clean
	$(MAKE) -C test-framework clean
