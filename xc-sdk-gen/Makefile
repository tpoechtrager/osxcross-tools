# Builds xc-sdk-gen.
#
#   make                  builds ./xc-sdk-gen
#   make install          installs it into $(DESTDIR)$(PREFIX)/bin
#   make check            builds and runs the tests (tests/run.sh)
#   make check-cross      builds with the default compiler, with MinGW and
#                         again, to check that the objects of the targets do
#                         not mix (tests/scripts/check-cross-build.sh)
#   make fuzz             builds the libFuzzer targets of fuzz/ (needs Clang)
#   make clean
#
#   CXX, CXXFLAGS, LDFLAGS   the compiler and additional flags; the objects
#                            of each target of the compiler (x86_64-w64-mingw32,
#                            x86_64-unknown-linux-gnu) are in obj/<target>/
#   CC                       the C compiler for liblzma (default: from CXX)
#   LIBDEFLATE_SOURCE=<file or dir>  the same for libdeflate
#   BZIP2_SOURCE=<file or dir>       the same for libbz2 (bzip2 1.0.8)
#   XZ_SOURCE=<file or dir>  the xz-utils tarball or source tree to build
#                            liblzma from, instead of downloading it
#   SYSTEM_LZMA, SYSTEM_LIBDEFLATE, SYSTEM_BZIP2 = auto|1|0
#                            use the library of the system if a test program
#                            passes (auto, default), always (1) or build the
#                            pinned version (0); see third_party/README.md
#   HOST_CXX                 the compiler of the build machine for the
#                            checksum tool, which is only built if there is
#                            no sha256sum, shasum or sha256 (default: c++)
#   PREFIX=<dir>             default: /usr/local
#   V=0                      print "CXX <file>" instead of the whole commands
#
# The libraries are built from the release tarballs named in
# third_party/*/*.version, unless the system has usable ones; see
# third_party/README.md.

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

include $(ROOT)/third_party/xz/xz.mk
include $(ROOT)/third_party/libdeflate/libdeflate.mk
include $(ROOT)/third_party/bzip2/bzip2.mk

CXXFLAGS ?= -O2
ALL_FLAGS = -std=c++11 -Wall -Wextra -MMD -MP -I$(ROOT)/src -I$(ROOT)/.. \
            $(XZ_CPPFLAGS) $(LIBDEFLATE_CPPFLAGS) $(BZIP2_CPPFLAGS) $(THREAD_FLAGS) $(CXXFLAGS)
OBJS = $(addprefix $(OBJ)/,$(LIB_SRCS:.cpp=.o) main.o) \
       $(addprefix $(OBJ)/common/,$(COMMON_SRCS:.cpp=.o) $(THREAD_SRCS:.cpp=.o)) $(XZ_OBJS) \
       $(LIBDEFLATE_OBJS) $(BZIP2_OBJS)

.PHONY: all install check check-cross fuzz clean FORCE
all: $(ROOT)/xc-sdk-gen$(EXE)

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export XG_CONFIG = $(CXX)|$(CC)|$(ALL_FLAGS)|$(XZ_CFLAGS)|$(LIBDEFLATE_CFLAGS)|$(BZIP2_CFLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$XG_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$XG_CONFIG" > $@

$(OBJ)/%.o: $(ROOT)/src/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(ALL_FLAGS) -c -o $@ $<

$(OBJ)/common/%.o: $(COMMON)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(ALL_FLAGS) -c -o $@ $<

$(ROOT)/xc-sdk-gen$(EXE): $(OBJS)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(XZ_LIBS) \
	  $(LIBDEFLATE_LIBS) $(BZIP2_LIBS) $(PLATFORM_LIBS)

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp $(ROOT)/xc-sdk-gen$(EXE) $(DESTDIR)$(PREFIX)/bin/xc-sdk-gen$(EXE)

check:
	$(ROOT)/tests/run.sh

check-cross:
	$(ROOT)/tests/scripts/check-cross-build.sh

fuzz:
	$(MAKE) -C $(ROOT)/fuzz

clean:
	rm -rf $(OBJ_ROOT) $(ROOT)/xc-sdk-gen $(ROOT)/xc-sdk-gen.exe

-include $(OBJS:.o=.d)
