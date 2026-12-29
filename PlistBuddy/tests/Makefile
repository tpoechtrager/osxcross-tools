# Builds the tests of PlistBuddy.
#
#   make              builds obj/unit-tests
#   make check        builds and runs everything
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
#   SANITIZE=...      sanitizers (default: address,undefined if they work,
#                     none on OpenBSD)
#   OPTIMIZE=...      the -O level (default: 1)
#   COVERAGE=1        build with Clang's source-based coverage; needs a Clang
#                     as CXX
#   V=1               print the whole commands instead of "CXX <file>"
#
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of PlistBuddy. The libraries of ../common/ are built into common/obj/
# with the sanitizers.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
COMMON_MODULES = base
include $(ROOT)/../common/tool-tests.mk
