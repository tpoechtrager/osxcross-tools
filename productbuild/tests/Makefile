# Builds the tests of productbuild.
#
#   make              builds obj/unit-tests
#   make check        builds and runs everything
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
#   CC=...            the C compiler for liblzma (default: from CXX)
#   SANITIZE=...      sanitizers (default: address,undefined if they work,
#                     none on OpenBSD)
#   OPTIMIZE=...      the -O level (default: 1)
#   COVERAGE=1        build with Clang's source-based coverage; needs a Clang
#                     as CXX
#   V=1               print the whole commands instead of "CXX <file>"
#   PYTHON=...        the Python 3 that the tests use as a reference (default:
#                     python3)
#
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of productbuild. The libraries of ../common/ are built into common/obj/
# with the sanitizers; liblzma is built without them.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
# The helpers of the tests of common/ (fixtures, Python, sinks).
HARNESS_SRCS = $(wildcard $(HARNESS)/*.cpp)
COMMON_MODULES = formats tls
include $(ROOT)/../common/tool-tests.mk
