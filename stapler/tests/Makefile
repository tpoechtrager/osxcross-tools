# Builds the tests of stapler.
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
#   PYTHON=...        the Python 3 that writes the test data (default:
#                     python3)
#
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of stapler. The libraries of ../common/ are built into common/obj/
# with the sanitizers; liblzma is built without them.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
# The helpers of the tests of common/ (fixtures, the test PKI, tickets).
HARNESS_SRCS = $(wildcard $(HARNESS)/*.cpp)
TEST_DEFINES = -DUT_CODESIGN='"$(abspath $(ROOT)/../codesign)/codesign"'
COMMON_MODULES = formats codesign tls
include $(ROOT)/../common/tool-tests.mk

# The codesign of this repository, which signs the test items. It shares the
# libraries of common/, so it is built after those of this build.
.PHONY: codesign-tool
all: $(DATA)/.generated codesign-tool

# The Mach-O files of common/, the executables of the test bundles.
$(DATA)/.generated: $(COMMON)/tests/scripts/gen-fixtures.py \
  $(wildcard $(COMMON)/tests/scripts/fixtures/*.py)
	@mkdir -p $(OBJ)
	$(call show,GEN test fixtures in $(DATA))
	$(Q)rm -rf $(DATA) && $(PYTHON) -I $< --out $(DATA) >/dev/null && \
	  touch $@

codesign-tool: | $(COMMON_LIBS)
	$(Q)$(MAKE) -C $(ROOT)/../codesign CXX='$(CXX)'
