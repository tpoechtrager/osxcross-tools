# Builds the tests of xc-project-build.
#
#   make              builds obj/unit-tests, the xc-project-build binary for
#                     the program tests with its link xcodebuild, and the
#                     test data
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
# obj/ of xc-project-build.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
# The objects are in obj/ itself, and the sources.mk of the tool comes first.
OBJ_SUBDIR =
TOOL_SOURCES_FIRST = 1
# The harness and the tests, in tests/ and up to two levels
# below it. The sources of the test projects are not part of them.
TEST_SRCS = $(filter-out %/coverage-exec.cpp $(HERE)projects/%, \
               $(wildcard $(HERE)*.cpp $(HERE)*/*.cpp $(HERE)*/*/*.cpp))

# The helpers of the tests of common/: Python, openssl, the test PKI and
# provisioning profiles.
HARNESS_SRCS = $(HARNESS)/python.cpp $(HARNESS)/openssl.cpp \
                $(HARNESS)/certificates.cpp $(HARNESS)/profiles.cpp \
                $(HARNESS)/macho-fixtures.cpp
TEST_DEFINES = -DUT_CODESIGN='"$(abspath $(ROOT)/../codesign)/codesign"' \
               -DUT_ACTOOL='"$(abspath $(ROOT)/../actool)/actool"' \
               -DUT_PRODUCTBUILD='"$(abspath $(ROOT)/../productbuild)/productbuild"'
# Provisioning profiles and signing identities need all of the crypto module.
COMMON_MODULES = formats resources codesign crypto
include $(ROOT)/../common/tool-tests.mk

PROGRAM_BIN = $(OBJ)/xc-project-build
PROGRAM_LINK = $(OBJ)/xcodebuild

.PHONY: codesign-tool productbuild-tool actool-tool
all: $(PROGRAM_BIN) $(PROGRAM_LINK) $(DATA)/.generated \
  codesign-tool productbuild-tool actool-tool

# The codesign, productbuild and actool of this repository, which tests run.
# They share the libraries of common/, so they are built after those of this
# build, one after the other.
codesign-tool: | $(COMMON_LIBS)
	$(Q)$(MAKE) -C $(ROOT)/../codesign CXX='$(CXX)'

productbuild-tool: | codesign-tool
	$(Q)$(MAKE) -C $(ROOT)/../productbuild CXX='$(CXX)'

actool-tool: | productbuild-tool
	$(Q)$(MAKE) -C $(ROOT)/../actool CXX='$(CXX)'

# The Mach-O files of common/, for the archives of the export tests.
$(DATA)/.generated: $(COMMON)/tests/scripts/gen-fixtures.py \
  $(wildcard $(COMMON)/tests/scripts/fixtures/*.py)
	@mkdir -p $(OBJ)
	$(call show,GEN test fixtures in $(DATA))
	$(Q)rm -rf $(DATA) && $(PYTHON) -I $< --out $(DATA) >/dev/null && \
	  touch $@

# The program that the tests in tests/program/ run.
# It trusts the profiles of the test PKI (harness/trust.cpp).
TRUST_OBJ = $(OBJ)/test/harness/trust.o
$(PROGRAM_BIN): $(LIB_OBJS) $(OBJ)/lib/main.o $(TRUST_OBJ) $(COMMON_LIBS) \
  $(COVERAGE_OBJ) $(OBJ)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(LIB_OBJS) $(OBJ)/lib/main.o \
	  $(TRUST_OBJ) \
	  $(COMMON_LIBS) $(COVERAGE_LINK) $(COMMON_LIB_LIBS) $(COMMON_LINK_AGAIN)

$(PROGRAM_LINK): $(PROGRAM_BIN)
	ln -sf xc-project-build $@

-include $(OBJ)/lib/main.d
