# Builds the tests of codesign.
#
#   make              builds obj/unit-tests, the codesign binary for the
#                     program tests and the test data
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
# The crypto backends are chosen as for codesign itself (see
# ../../common/crypto/crypto.mk).
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of codesign.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
# The objects are in obj/ itself, and the sources.mk of the tool comes first.
OBJ_SUBDIR =
TOOL_SOURCES_FIRST = 1
# The version string of codesign in the tests.
TEST_VERSION = test

TOOL_FLAGS = -std=c++11 -I$(SRC) -DCODESIGN_VERSION='"$(TEST_VERSION)"'
CONFIG_EXTRA = $(TEST_VERSION)

# The helpers of the tests of common/ (OpenSSL tool, Python, fixtures).
# car-edit.cpp, known-archives.cpp, package-check.cpp, bom-fixtures.cpp and
# image.cpp need the formats library, which codesign does not link.
HARNESS_SRCS = $(filter-out %/car-edit.cpp %/known-archives.cpp %/image.cpp \
                  %/volume-lister.cpp %/package-check.cpp %/bom-fixtures.cpp, \
                  $(wildcard $(HARNESS)/*.cpp))

# The trust of --check-profiles and the team ID of signatures, which
# harness/trust.cpp and harness/team.cpp replace.
APPLE_TRUST = $(OBJ)/lib/verify/trust.o $(OBJ)/lib/identity/team.o
TEST_LIB_OBJS = $(filter-out $(APPLE_TRUST),$(LIB_OBJS))
COMMON_MODULES = codesign tls crypto
include $(ROOT)/../common/tool-tests.mk

CODESIGN_BIN = $(OBJ)/codesign
# The same with Apple's roots, as the installed program has them.
APPLE_TRUST_BIN = $(OBJ)/codesign-apple-trust

all: $(CODESIGN_BIN) $(APPLE_TRUST_BIN)

# The program that the tests in tests/program/ run, with the roots of the
# tests for --check-profiles.
$(CODESIGN_BIN): $(filter-out $(APPLE_TRUST),$(LIB_OBJS)) $(OBJ)/lib/main.o \
  $(OBJ)/test/harness/trust.o $(OBJ)/test/harness/team.o $(COMMON_LIBS) $(COVERAGE_OBJ) $(OBJ)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(filter-out $(APPLE_TRUST),$(LIB_OBJS)) $(OBJ)/lib/main.o $(OBJ)/test/harness/trust.o $(OBJ)/test/harness/team.o $(COMMON_LIBS) \
	  $(COVERAGE_LINK) $(COMMON_LIB_LIBS) $(COMMON_LINK_AGAIN)

$(APPLE_TRUST_BIN): $(LIB_OBJS) $(OBJ)/lib/main.o $(COMMON_LIBS) \
  $(COVERAGE_OBJ) $(OBJ)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(LIB_OBJS) $(OBJ)/lib/main.o $(COMMON_LIBS) \
	  $(COVERAGE_LINK) $(COMMON_LIB_LIBS) $(COMMON_LINK_AGAIN)

-include $(OBJ)/lib/main.d
