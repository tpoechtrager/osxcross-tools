# Builds the part of libdeflate that the tools use: the deflate compressor and
# decompressor, the gzip compressor and decompressor (with CRC-32) and
# Adler-32. libdeflate's own build system is not used. See README.md.
#
# The objects go into the library of the formats as archive members, so a
# program links only those that its code refers to: the gzip decompressor
# (gzip_decompress.c) is used by compress/gzip-reference.cpp only, which the
# tests and fuzz targets use.
#
# The including Makefile sets THIRD_PARTY_OBJ (the directory of the objects),
# THIRD_PARTY_SRC_ROOT (where the source is unpacked) and CXX before it
# includes this file, and compiles the C files with the rules below. It
# then uses:
#
#   LIBDEFLATE_OBJS      the objects of libdeflate, in $(THIRD_PARTY_OBJ)/libdeflate/
#   LIBDEFLATE_CPPFLAGS  the include path for compress/gzip.cpp,
#                       compress/gzip-reference.cpp and compress/zlib.cpp
#   LIBDEFLATE_LIBS      the system library to link, if it is used
#
# Variables:
#
#   SYSTEM_LIBDEFLATE=auto|1|0, SYSTEM_LIBDEFLATE_CFLAGS,
#   SYSTEM_LIBDEFLATE_LIBS
#                  use the libdeflate of the system instead of building ours
#                  (see system-lib.mk; the pinned source is not downloaded
#                  then)
#   LIBDEFLATE_SOURCE=<tarball or directory>
#                  use this instead of downloading the release (tarball:
#                  its SHA-256 is checked; directory: used as it is, for
#                  an offline build with a source that is not this version)
#   CC             the C compiler (default: derived from CXX, as for xz)
#   LIBDEFLATE_CFLAGS  flags for the C files (default: -O2)

LIBDEFLATE_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(LIBDEFLATE_DIR)/libdeflate.version

# The tarball is kept here, outside of obj/, so that "make clean" does not
# download it again.
LIBDEFLATE_DOWNLOAD := $(LIBDEFLATE_DIR)/download

ifeq ($(origin CC),default)
CC := $(patsubst %c++,%cc,$(patsubst %g++,%gcc,$(patsubst %clang++,%clang,$(CXX))))
endif
LIBDEFLATE_CFLAGS ?= -O2

# The system library or ours (SYSTEM_LIBDEFLATE, see system-lib.mk).
SYSTEM_LIBDEFLATE ?= $(if $(filter win32,$(PLATFORM)),0,auto)
SYSLIB_NAME := libdeflate
SYSLIB_VAR := LIBDEFLATE
SYSLIB_PC := libdeflate
SYSLIB_DEFAULT_LIBS := -ldeflate
SYSLIB_PINNED := $(LIBDEFLATE_VERSION)
include $(LIBDEFLATE_DIR)/../system-lib.mk

LIBDEFLATE_LIBS :=

ifneq ($(SYSLIB_USE),)
LIBDEFLATE_OBJS :=
LIBDEFLATE_CPPFLAGS := $(SYSTEM_LIBDEFLATE_CFLAGS)
LIBDEFLATE_LIBS := $(SYSTEM_LIBDEFLATE_LIBS)
else

ifneq ($(LIBDEFLATE_SOURCE),)
ifneq ($(wildcard $(LIBDEFLATE_SOURCE)/libdeflate.h),)
LIBDEFLATE_SRC := $(abspath $(LIBDEFLATE_SOURCE))
endif
endif

ifeq ($(LIBDEFLATE_SRC),)
LIBDEFLATE_SRC := $(THIRD_PARTY_SRC_ROOT)/libdeflate-src
ifneq ($(MAKECMDGOALS),clean)
LIBDEFLATE_FETCH := $(shell LIBDEFLATE_SOURCE='$(LIBDEFLATE_SOURCE)' \
              HOST_CXX='$(HOST_CXX)' OWN_SHASUM='$(OWN_SHASUM)' \
              MAKE='$(MAKE)' \
              sh '$(LIBDEFLATE_DIR)/../../../lock.sh' '$(LIBDEFLATE_SRC).lock' \
              sh '$(LIBDEFLATE_DIR)/../fetch.sh' libdeflate '$(LIBDEFLATE_DOWNLOAD)' \
              '$(LIBDEFLATE_SRC)' 1>&2 || echo failed)
ifneq ($(LIBDEFLATE_FETCH),)
$(error cannot make the source of libdeflate available (see above))
endif
endif
endif

LIBDEFLATE_CPPFLAGS := -I$(LIBDEFLATE_SRC)

# The paths are relative to lib/. The x86 and ARM files are empty on other
# processors.
LIBDEFLATE_SRCS = \
  adler32.c arm/cpu_features.c crc32.c deflate_compress.c \
  deflate_decompress.c gzip_compress.c gzip_decompress.c utils.c \
  x86/cpu_features.c

LIBDEFLATE_OBJS = $(addprefix $(THIRD_PARTY_OBJ)/libdeflate/,$(LIBDEFLATE_SRCS:.c=.o))

# -w: the code of libdeflate is not ours, and it builds as it is.
$(THIRD_PARTY_OBJ)/libdeflate/%.o: $(LIBDEFLATE_SRC)/lib/%.c
	@mkdir -p $(@D)
	$(call show,CC  libdeflate/$*.c)
	$(Q)$(CC) $(LIBDEFLATE_CFLAGS) -w -MD -MP -I$(LIBDEFLATE_SRC) \
	  -I$(LIBDEFLATE_SRC)/lib -c -o $@ $<
endif
