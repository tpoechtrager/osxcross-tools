# Builds the tests of notarytool.
#
#   make              builds obj/unit-tests, ../notarytool for a test of the
#                     program itself, ../codesign/codesign, which signs the
#                     programs that the tests check, and the test data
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
#   PYTHON=...        the Python 3 that writes the test data (default:
#                     python3)
#   DATA=...          where the test data goes (default: obj/data)
#
# The crypto and TLS backends are chosen as for notarytool itself (see
# ../../common/crypto/crypto.mk and ../../common/tls/tls.mk).
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of notarytool.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
# The objects are in obj/ itself, and the sources.mk of the tool comes first.
OBJ_SUBDIR =
TOOL_SOURCES_FIRST = 1

# The helpers of the tests of common/ (OpenSSL tool, Python, fixtures).
# car-edit.cpp, known-archives.cpp, package-check.cpp, bom-fixtures.cpp and
# image.cpp need the formats library, which notarytool does not link.
HARNESS_SRCS = $(filter-out %/car-edit.cpp %/known-archives.cpp %/image.cpp \
                  %/volume-lister.cpp %/package-check.cpp %/bom-fixtures.cpp, \
                  $(wildcard $(HARNESS)/*.cpp))

TEST_DEFINES = -DUT_CODESIGN='"$(CODESIGN_BIN)"' \
               -DUT_NOTARYTOOL='"$(NOTARYTOOL_BIN)"'
COMMON_MODULES = codesign tls
include $(ROOT)/../common/tool-tests.mk

CODESIGN_BIN = $(abspath $(ROOT)/../codesign)/codesign
NOTARYTOOL_BIN = $(ROOT)/notarytool

all: $(CODESIGN_BIN) $(NOTARYTOOL_BIN)

# Their own Makefiles know what they depend on. The order avoids two builds of
# the libraries at the same time.
$(NOTARYTOOL_BIN): $(CODESIGN_BIN)
$(CODESIGN_BIN) $(NOTARYTOOL_BIN): FORCE
	$(Q)$(MAKE) --no-print-directory -C $(@D) CXX='$(CXX)' CRYPTO_QUIET=1
