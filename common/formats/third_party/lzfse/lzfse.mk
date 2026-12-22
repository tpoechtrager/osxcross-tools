# Builds the LZFSE library of Apple (release 1.0, BSD-3-Clause) when LZFSE=1.
# It decodes the LZFSE data of Apple Archive streams, AEA files, ULFO disk
# images and HFS+ files (decmpfs types 11 and 12). Without it, such data is
# reported as not supported. See README.md.
#
# The including Makefile sets THIRD_PARTY_OBJ (the directory of the objects),
# THIRD_PARTY_SRC_ROOT (where the source is unpacked) and CXX before it
# includes this file, and compiles the C files with the rules below. It
# then uses:
#
#   LZFSE_OBJS      the objects of the library, in $(THIRD_PARTY_OBJ)/lzfse/
#   LZFSE_CPPFLAGS  the define OSXCROSS_TOOLS_LZFSE=1 and the include path
#                   for compress/lzfse.cpp (empty without LZFSE=1)
#   LZFSE_LIBS      the system library to link, if it is used
#
# Variables:
#
#   LZFSE=0|1      build the support for LZFSE (default: 0)
#   SYSTEM_LZFSE=auto|1|0, SYSTEM_LZFSE_CFLAGS, SYSTEM_LZFSE_LIBS
#                  use the liblzfse of the system instead of building ours
#                  (see system-lib.mk; the pinned source is not downloaded
#                  then)
#   LZFSE_SOURCE=<tarball or directory>
#                  use this instead of downloading the release (tarball:
#                  its SHA-256 is checked; directory: used as it is, for
#                  an offline build with a source that is not this version)
#   CC             the C compiler (default: derived from CXX, as for xz)
#   LZFSE_CFLAGS   flags for the C files (default: -O2)

LZFSE_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(LZFSE_DIR)/lzfse.version

LZFSE ?= 0
ifeq ($(filter 0 1,$(LZFSE)),)
$(error LZFSE must be 0 or 1)
endif

LZFSE_OBJS :=
LZFSE_CPPFLAGS :=
LZFSE_LIBS :=
LZFSE_CONFIG := LZFSE=$(LZFSE)

ifeq ($(LZFSE),1)

# The tarball is kept here, outside of obj/, so that "make clean" does not
# download it again.
LZFSE_DOWNLOAD := $(LZFSE_DIR)/download

ifeq ($(origin CC),default)
CC := $(patsubst %c++,%cc,$(patsubst %g++,%gcc,$(patsubst %clang++,%clang,$(CXX))))
endif
LZFSE_CFLAGS ?= -O2

# The system library or ours (SYSTEM_LZFSE, see system-lib.mk).
SYSTEM_LZFSE ?= $(if $(filter win32,$(PLATFORM)),0,auto)
SYSLIB_NAME := lzfse
SYSLIB_VAR := LZFSE
SYSLIB_PC := lzfse
SYSLIB_DEFAULT_LIBS := -llzfse
SYSLIB_PINNED := $(LZFSE_VERSION)
include $(LZFSE_DIR)/../system-lib.mk

ifneq ($(SYSLIB_USE),)
LZFSE_CPPFLAGS := -DOSXCROSS_TOOLS_LZFSE=1 $(SYSTEM_LZFSE_CFLAGS)
LZFSE_LIBS := $(SYSTEM_LZFSE_LIBS)
else

ifneq ($(LZFSE_SOURCE),)
ifneq ($(wildcard $(LZFSE_SOURCE)/src/lzfse.h),)
LZFSE_SRC := $(abspath $(LZFSE_SOURCE))
endif
endif

ifeq ($(LZFSE_SRC),)
LZFSE_SRC := $(THIRD_PARTY_SRC_ROOT)/lzfse-src
ifneq ($(MAKECMDGOALS),clean)
LZFSE_FETCH := $(shell LZFSE_SOURCE='$(LZFSE_SOURCE)' \
              HOST_CXX='$(HOST_CXX)' OWN_SHASUM='$(OWN_SHASUM)' \
              MAKE='$(MAKE)' \
              sh '$(LZFSE_DIR)/../../../lock.sh' '$(LZFSE_SRC).lock' \
              sh '$(LZFSE_DIR)/../fetch.sh' lzfse '$(LZFSE_DOWNLOAD)' \
              '$(LZFSE_SRC)' 1>&2 || echo failed)
ifneq ($(LZFSE_FETCH),)
$(error cannot make the source of lzfse available (see above))
endif
endif
endif

LZFSE_CPPFLAGS := -DOSXCROSS_TOOLS_LZFSE=1 -I$(LZFSE_SRC)/src

# The decoder and the encoder (the encoder is only used by the tests and by
# the test of a system library).
LZFSE_SRCS = \
  lzfse_decode.c lzfse_decode_base.c lzfse_encode.c lzfse_encode_base.c \
  lzfse_fse.c lzvn_decode_base.c lzvn_encode_base.c

LZFSE_OBJS = $(addprefix $(THIRD_PARTY_OBJ)/lzfse/,$(LZFSE_SRCS:.c=.o))

# -w: the code of Apple is not ours, and it builds as it is. It is C99; old
# compilers (GCC 4.9) default to C90.
$(THIRD_PARTY_OBJ)/lzfse/%.o: $(LZFSE_SRC)/src/%.c
	@mkdir -p $(@D)
	$(call show,CC  lzfse/$*.c)
	$(Q)$(CC) $(LZFSE_CFLAGS) -std=gnu99 -w -MD -MP -I$(LZFSE_SRC)/src \
	  -c -o $@ $<
endif
endif
