# Builds pkgutil.
#
#   make                  builds ./pkgutil and ./lsbom
#   make install          installs it into $(DESTDIR)$(PREFIX)/bin
#   make check            builds and runs the tests (tests/run.sh)
#   make clean
#
#   CXX, CXXFLAGS, LDFLAGS   the compiler and additional flags; the objects
#                            of each target of the compiler (x86_64-w64-mingw32,
#                            x86_64-unknown-linux-gnu) are in obj/<target>/
#   CC                       the C compiler for liblzma (default: from CXX)
#   LIBDEFLATE_SOURCE=<file or dir>  the same for libdeflate
#   BZIP2_SOURCE=<file or dir>       the same for libbz2 (bzip2 1.0.8)
#   LZFSE=1                  build the support for LZFSE (the library of
#                            Apple, release 1.0); default: 0, then LZFSE data
#                            is not supported
#   LZFSE_SOURCE=<file or dir>       the same for the LZFSE library
#   XZ_SOURCE=<file or dir>  the xz-utils tarball or source tree to build
#                            liblzma from, instead of downloading it
#   SYSTEM_LZMA, SYSTEM_LIBDEFLATE, SYSTEM_BZIP2, SYSTEM_LZFSE = auto|1|0
#                            use the library of the system if a test program
#                            passes (auto, default), always (1) or build the
#                            pinned version (0); see ../common/formats/third_party/README.md
#   ENABLE_OPENSSL=auto|1|0  use OpenSSL for the checksums (see
#                            ../common/crypto/crypto.mk), default: auto
#   HOST_CXX                 the compiler of the build machine for the
#                            checksum tool, which is only built if there is
#                            no sha256sum, shasum or sha256 (default: c++)
#   PREFIX=<dir>             default: /usr/local
#   V=0                      print "CXX <file>" instead of the whole commands
#   PCH=0                    build without the precompiled header (see
#                            ../common/README.md)
#
# The libraries are built from the release tarballs named in
# ../common/formats/third_party/*/*.version, unless the system has usable ones;
# see ../common/formats/third_party/README.md.

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
COMMON := $(abspath $(ROOT)/../common)
OBJ_ROOT := $(ROOT)/obj
PREFIX ?= /usr/local

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(shell command -v clang++ 2>/dev/null || echo g++)
endif

# One directory of objects for each target of the compiler, so that a build with
# another compiler (MinGW after a Linux build, in the same tree) does not link
# the objects of the first. The programs and the data are in OBJ_ROOT.
OBJ_TARGET := $(or $(strip $(shell $(CXX) -dumpmachine 2>/dev/null)),unknown)
OBJ := $(OBJ_ROOT)/$(OBJ_TARGET)

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

CXXFLAGS ?= -O2
ALL_FLAGS = -std=c++11 -Wall -Wextra -MD -MP -I$(ROOT)/src -I$(ROOT)/.. \
            $(THREAD_FLAGS) $(LARGEFILE_FLAGS) $(CXXFLAGS) \
            $(COMMON_PCH_FLAGS)
OBJS = $(addprefix $(OBJ)/,$(LIB_SRCS:.cpp=.o) main.o)
LSBOM_OBJS = $(addprefix $(OBJ)/,$(LIB_SRCS:.cpp=.o) lsbom/main.o)

# The libraries of common/, built into common/obj/.
COMMON_MODULES = formats codesign
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
PCH ?= 1
COMMON_PCH = $(PCH)
include $(COMMON)/library.mk

.PHONY: all install check clean FORCE
all: $(ROOT)/pkgutil$(EXE) $(ROOT)/lsbom$(EXE)

include $(COMMON)/build-info.mk

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export PT_CONFIG = $(CXX)|$(CXX_ID)|$(ALL_FLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$PT_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$PT_CONFIG" > $@

$(OBJ)/%.o: $(ROOT)/src/%.cpp $(OBJ)/.config $(COMMON_PCH_FILE)
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(ALL_FLAGS) -c -o $@ $<

# Switching back to a cached library can make it older than the tool. The file
# is not in obj/<target>/: the program of another target has the same name,
# except for .exe.
$(OBJ_ROOT)/.link$(EXE): export LINK_CONFIG = $(OBJS)|$(COMMON_LIBS)|$(COMMON_LIB_LIBS)|$(PLATFORM_LIBS)|$(LDFLAGS)
$(OBJ_ROOT)/.link$(EXE): FORCE
	@mkdir -p $(OBJ_ROOT)
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@

$(ROOT)/pkgutil$(EXE): $(OBJS) $(COMMON_LIBS) $(OBJ_ROOT)/.link$(EXE)
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(COMMON_LIBS) \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

$(ROOT)/lsbom$(EXE): $(LSBOM_OBJS) $(COMMON_LIBS) $(OBJ_ROOT)/.link$(EXE)
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(LSBOM_OBJS) \
	  $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp $(ROOT)/pkgutil$(EXE) $(DESTDIR)$(PREFIX)/bin/pkgutil$(EXE)
	cp $(ROOT)/lsbom$(EXE) $(DESTDIR)$(PREFIX)/bin/lsbom$(EXE)

check:
	$(ROOT)/tests/run.sh

clean:
	rm -rf $(OBJ_ROOT) $(ROOT)/pkgutil $(ROOT)/pkgutil.exe \
	  $(ROOT)/lsbom $(ROOT)/lsbom.exe

-include $(OBJS:.o=.d) $(OBJ)/lsbom/main.d
