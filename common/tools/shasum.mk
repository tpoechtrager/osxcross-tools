# Builds the checksum tool "shasum" (shasum.cpp), which the build of
# xc-sdk-gen uses when the system has none of sha256sum, shasum and sha256.
# It is built for the machine that runs the build, not for the target of
# the tools, so it has a compiler of its own.
#
# This file is a Makefile of its own, run by xc-sdk-gen/third_party/fetch.sh:
#
#   make -f common/tools/shasum.mk OUT=<program>
#
#   HOST_CXX=...   the C++ compiler of the build machine (default: c++)
#   OUT=<file>     the program to write
#
# The program links the crypto and base libraries, which library.mk builds
# with HOST_CXX into common/obj/. It uses the builtin SHA code only: the
# crypto module is built without OpenSSL, and without Apple's certificates,
# whose checksums this program may be needed for.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
HOST_CXX ?= c++
HOST_CXXFLAGS ?= -O1

CXX := $(HOST_CXX)
ENABLE_OPENSSL = 0
export CRYPTO_APPLE_CERTS = 0
COMMON_MODULES = crypto
COMMON_LIB_CXXFLAGS = $(HOST_CXXFLAGS)
include $(HERE)../library.mk

$(OUT): $(HERE)shasum.cpp $(COMMON_LIBS)
	$(HOST_CXX) -std=c++11 $(HOST_CXXFLAGS) -I$(HERE)../.. -o $@ \
	  $(HERE)shasum.cpp $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS)
