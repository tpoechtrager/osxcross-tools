# Builds libbz2 of bzip2 1.0.8, which xc-sdk-gen uses for the bzip2 blocks of
# disk images. The Makefile of bzip2 is not used. See README.md.
#
# The including Makefile sets THIRD_PARTY_OBJ (the directory of the objects),
# THIRD_PARTY_SRC_ROOT (where the source is unpacked) and CXX before it
# includes this file, and compiles the C files with the rules below. It
# then uses:
#
#   BZIP2_OBJS      the objects of libbz2, in $(THIRD_PARTY_OBJ)/bzip2/
#   BZIP2_CPPFLAGS  the include path for compress/bzip2.cpp
#   BZIP2_LIBS      the system library to link, if it is used
#
# Variables:
#
#   SYSTEM_BZIP2=auto|1|0, SYSTEM_BZIP2_CFLAGS, SYSTEM_BZIP2_LIBS
#                  use the libbz2 of the system instead of building ours
#                  (see system-lib.mk; the pinned source is not downloaded
#                  then)
#   BZIP2_SOURCE=<tarball or directory>
#                  use this instead of downloading the release (tarball:
#                  its SHA-256 is checked; directory: used as it is, for
#                  an offline build with a source that is not this version)
#   CC             the C compiler (default: derived from CXX, as for xz)
#   BZIP2_CFLAGS   flags for the C files (default: -O2)

BZIP2_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(BZIP2_DIR)/bzip2.version

# The tarball is kept here, outside of obj/, so that "make clean" does not
# download it again.
BZIP2_DOWNLOAD := $(BZIP2_DIR)/download

ifeq ($(origin CC),default)
CC := $(patsubst %c++,%cc,$(patsubst %g++,%gcc,$(patsubst %clang++,%clang,$(CXX))))
endif
BZIP2_CFLAGS ?= -O2

# The system library or ours (SYSTEM_BZIP2, see system-lib.mk).
SYSTEM_BZIP2 ?= $(if $(filter win32,$(PLATFORM)),0,auto)
SYSLIB_NAME := bzip2
SYSLIB_VAR := BZIP2
SYSLIB_PC := bzip2
SYSLIB_DEFAULT_LIBS := -lbz2
SYSLIB_PINNED := $(BZIP2_VERSION)
include $(BZIP2_DIR)/../system-lib.mk

BZIP2_LIBS :=

ifneq ($(SYSLIB_USE),)
BZIP2_OBJS :=
BZIP2_CPPFLAGS := $(SYSTEM_BZIP2_CFLAGS)
BZIP2_LIBS := $(SYSTEM_BZIP2_LIBS)
else

ifneq ($(BZIP2_SOURCE),)
ifneq ($(wildcard $(BZIP2_SOURCE)/bzlib.h),)
BZIP2_SRC := $(abspath $(BZIP2_SOURCE))
endif
endif

ifeq ($(BZIP2_SRC),)
BZIP2_SRC := $(THIRD_PARTY_SRC_ROOT)/bzip2-src
ifneq ($(MAKECMDGOALS),clean)
BZIP2_FETCH := $(shell BZIP2_SOURCE='$(BZIP2_SOURCE)' \
              HOST_CXX='$(HOST_CXX)' OWN_SHASUM='$(OWN_SHASUM)' \
              MAKE='$(MAKE)' \
              sh '$(BZIP2_DIR)/../../../lock.sh' '$(BZIP2_SRC).lock' \
              sh '$(BZIP2_DIR)/../fetch.sh' bzip2 '$(BZIP2_DOWNLOAD)' \
              '$(BZIP2_SRC)' 1>&2 || echo failed)
ifneq ($(BZIP2_FETCH),)
$(error cannot make the source of bzip2 available (see above))
endif
endif
endif

BZIP2_CPPFLAGS := -I$(BZIP2_SRC)

# The library without the bzip2 program. bzlib.c calls the compressor, so its
# files are needed to link, although xc-sdk-gen only decompresses.
BZIP2_SRCS = \
  blocksort.c bzlib.c compress.c crctable.c decompress.c huffman.c \
  randtable.c

BZIP2_OBJS = $(addprefix $(THIRD_PARTY_OBJ)/bzip2/,$(BZIP2_SRCS:.c=.o))

# -w: the code of bzip2 is not ours, and it builds as it is.
# -D_FILE_OFFSET_BITS=64 is what bzip2's own Makefile passes.
$(THIRD_PARTY_OBJ)/bzip2/%.o: $(BZIP2_SRC)/%.c
	@mkdir -p $(@D)
	$(call show,CC  bzip2/$*.c)
	$(Q)$(CC) $(BZIP2_CFLAGS) -w -MD -MP -D_FILE_OFFSET_BITS=64 \
	  -I$(BZIP2_SRC) -c -o $@ $<
endif
