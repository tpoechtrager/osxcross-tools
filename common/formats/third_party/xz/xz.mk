# Builds the part of liblzma that xc-sdk-gen uses: the xz container with
# LZMA1 and LZMA2 (encoder and decoder, both multithreaded) and the CRC32,
# CRC64 and SHA-256 checks. xz's own build system is not used; the file
# list and the defines come from xz's CMakeLists.txt. See README.md.
#
# The including Makefile sets THIRD_PARTY_OBJ (the directory of the objects),
# THIRD_PARTY_SRC_ROOT (where the source is unpacked, the same for every
# target of the compiler) and CXX before it
# includes this file, and compiles the C files with the rules below. It
# then uses:
#
#   XZ_OBJS        the objects of liblzma, in $(THIRD_PARTY_OBJ)/xz/
#   XZ_CPPFLAGS    the include path and defines for compress/xz.cpp
#   XZ_LIBS        the libraries to link (-pthread, or the system library)
#
# Variables:
#
#   SYSTEM_LZMA=auto|1|0, SYSTEM_LZMA_CFLAGS, SYSTEM_LZMA_LIBS
#                  use the liblzma of the system instead of building ours
#                  (see system-lib.mk; the pinned source is not downloaded
#                  then)
#   XZ_SOURCE=<tarball or directory>
#                  use this instead of downloading the release (tarball:
#                  its SHA-256 is checked; directory: used as it is, for
#                  an offline build with a source that is not this version)
#   CC             the C compiler (default: derived from CXX: clang++ gives
#                  clang, g++ gives gcc, x86_64-w64-mingw32-g++ gives
#                  x86_64-w64-mingw32-gcc)
#   XZ_CFLAGS      flags for the C files (default: -O2)

XZ_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(XZ_DIR)/xz.version

# The tarball is kept here, outside of obj/, so that "make clean" does not
# download it again.
XZ_DOWNLOAD := $(XZ_DIR)/download

ifeq ($(origin CC),default)
CC := $(patsubst %c++,%cc,$(patsubst %g++,%gcc,$(patsubst %clang++,%clang,$(CXX))))
endif
XZ_CFLAGS ?= -O2

# The system library or ours (SYSTEM_LZMA, see system-lib.mk).
SYSTEM_LZMA ?= $(if $(filter win32,$(PLATFORM)),0,auto)
SYSLIB_NAME := xz
SYSLIB_VAR := LZMA
SYSLIB_PC := liblzma
SYSLIB_DEFAULT_LIBS := -llzma
SYSLIB_PINNED := $(XZ_VERSION)
include $(XZ_DIR)/../system-lib.mk

ifneq ($(SYSLIB_USE),)
XZ_OBJS :=
XZ_CPPFLAGS := $(SYSTEM_LZMA_CFLAGS)
XZ_LIBS := $(SYSTEM_LZMA_LIBS) $(THREAD_FLAGS)
else

ifneq ($(XZ_SOURCE),)
ifneq ($(wildcard $(XZ_SOURCE)/src/liblzma/api/lzma.h),)
XZ_SRC := $(abspath $(XZ_SOURCE))
endif
endif

ifeq ($(XZ_SRC),)
XZ_SRC := $(THIRD_PARTY_SRC_ROOT)/xz-src
# Downloads and unpacks the source when it is not there yet. It runs every
# time make reads the Makefile, except for "make clean".
ifneq ($(MAKECMDGOALS),clean)
XZ_FETCH := $(shell XZ_SOURCE='$(XZ_SOURCE)' HOST_CXX='$(HOST_CXX)' \
              OWN_SHASUM='$(OWN_SHASUM)' MAKE='$(MAKE)' \
              sh '$(XZ_DIR)/../../../lock.sh' '$(XZ_SRC).lock' \
              sh '$(XZ_DIR)/../fetch.sh' xz \
              '$(XZ_DOWNLOAD)' '$(XZ_SRC)' 1>&2 || echo failed)
ifneq ($(XZ_FETCH),)
$(error cannot make the source of xz-utils available (see above))
endif
endif
endif

XZ_LIBDIR := $(XZ_SRC)/src/liblzma

# Windows threads (Vista and later) with MinGW, POSIX threads elsewhere.
ifeq ($(PLATFORM),win32)
XZ_THREADS := -DMYTHREAD_VISTA -D_WIN32_WINNT=0x0600
XZ_LIBS :=
else
XZ_THREADS := -DMYTHREAD_POSIX
XZ_LIBS := -pthread
endif

XZ_CPPFLAGS := -I$(XZ_LIBDIR)/api -DLZMA_API_STATIC

XZ_DEFINES = -DLZMA_API_STATIC $(XZ_THREADS) \
  -DHAVE_STDBOOL_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H \
  -DHAVE_CHECK_CRC32 -DHAVE_CHECK_CRC64 -DHAVE_CHECK_SHA256 \
  -DHAVE_ENCODERS -DHAVE_DECODERS \
  -DHAVE_ENCODER_LZMA1 -DHAVE_ENCODER_LZMA2 \
  -DHAVE_DECODER_LZMA1 -DHAVE_DECODER_LZMA2 \
  -DHAVE_MF_HC3 -DHAVE_MF_HC4 -DHAVE_MF_BT2 -DHAVE_MF_BT3 -DHAVE_MF_BT4 \
  -DNDEBUG
XZ_INCLUDES = $(addprefix -I$(XZ_LIBDIR)/,api common check lz rangecoder \
                lzma delta simple) -I$(XZ_SRC)/src/common

# The paths are relative to src/liblzma/.
XZ_SRCS = \
  check/check.c check/crc32_fast.c check/crc64_fast.c check/sha256.c \
  common/alone_decoder.c common/auto_decoder.c \
  common/block_buffer_decoder.c common/block_buffer_encoder.c \
  common/block_decoder.c common/block_encoder.c \
  common/block_header_decoder.c common/block_header_encoder.c \
  common/block_util.c common/common.c common/easy_buffer_encoder.c \
  common/easy_decoder_memusage.c common/easy_encoder.c \
  common/easy_encoder_memusage.c common/easy_preset.c \
  common/file_info.c common/filter_buffer_decoder.c \
  common/filter_buffer_encoder.c common/filter_common.c \
  common/filter_decoder.c common/filter_encoder.c \
  common/filter_flags_decoder.c common/filter_flags_encoder.c \
  common/index.c common/index_decoder.c common/index_encoder.c \
  common/index_hash.c common/outqueue.c \
  common/stream_buffer_decoder.c common/stream_buffer_encoder.c \
  common/stream_decoder.c common/stream_decoder_mt.c \
  common/stream_encoder.c common/stream_encoder_mt.c \
  common/stream_flags_common.c common/stream_flags_decoder.c \
  common/stream_flags_encoder.c common/string_conversion.c \
  common/vli_decoder.c common/vli_encoder.c common/vli_size.c \
  lz/lz_decoder.c lz/lz_encoder.c lz/lz_encoder_mf.c \
  lzma/fastpos_table.c \
  lzma/lzma2_decoder.c lzma/lzma2_encoder.c lzma/lzma_decoder.c \
  lzma/lzma_encoder.c lzma/lzma_encoder_optimum_fast.c \
  lzma/lzma_encoder_optimum_normal.c lzma/lzma_encoder_presets.c \
  rangecoder/price_table.c

XZ_OBJS = $(addprefix $(THIRD_PARTY_OBJ)/xz/,$(XZ_SRCS:.c=.o))

# -w: the code of xz is not ours, and it builds as it is.
$(THIRD_PARTY_OBJ)/xz/%.o: $(XZ_LIBDIR)/%.c
	@mkdir -p $(@D)
	$(call show,CC  xz/$*.c)
	$(Q)$(CC) $(XZ_CFLAGS) -w -MD -MP $(XZ_DEFINES) $(XZ_INCLUDES) -c -o $@ $<
endif
