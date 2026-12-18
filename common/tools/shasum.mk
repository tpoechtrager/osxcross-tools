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

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
HOST_CXX ?= c++
HOST_CXXFLAGS ?= -O1

$(OUT): $(HERE)shasum.cpp $(HERE)../util/sha.cpp $(HERE)../util/sha.h
	$(HOST_CXX) -std=c++11 $(HOST_CXXFLAGS) -I$(HERE)../.. -o $@ \
	  $(HERE)shasum.cpp $(HERE)../util/sha.cpp
