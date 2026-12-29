# Builds the tests of xc-project-build.
#
#   make              builds obj/unit-tests, the xc-project-build binary for
#                     the program tests with its link xcodebuild, and the
#                     test data
#   make check        builds and runs everything
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
#   SANITIZE=...      sanitizers (default: address,undefined; none on OpenBSD)
#   OPTIMIZE=...      the -O level (default: 1)
#   COVERAGE=1        build with Clang's source-based coverage; needs a Clang
#                     as CXX
#   V=1               print the whole commands instead of "CXX <file>"
#
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of xc-project-build.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
# The test framework, shared with the other tools of the repository.
FRAMEWORK := $(abspath $(ROOT)/../test-framework)
# The code shared with the other tools of the repository.
COMMON := $(abspath $(ROOT)/../common)
OBJ := $(HERE)obj
# The framework wants a data directory; these tests have no generated data.
DATA = $(OBJ)/data
HOST_OS := $(shell uname -s)

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(shell command -v clang++ 2>/dev/null || echo g++)
endif
ifeq ($(HOST_OS),OpenBSD)
SANITIZE ?=
else
SANITIZE ?= address,undefined
endif
OPTIMIZE ?= 1
COVERAGE ?=

include $(ROOT)/sources.mk
include $(COMMON)/sources.mk

# A short line per step, or with V=1 the whole command.
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

COMMON_FLAGS = -g -O$(OPTIMIZE) -Wall -Wextra -MD -MP $(LARGEFILE_FLAGS)
ifneq ($(strip $(SANITIZE)),)
COMMON_FLAGS += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer
endif

ifneq ($(strip $(COVERAGE)),)
COMMON_FLAGS += -fprofile-instr-generate -fcoverage-mapping
# execvp() and raise() end a process without writing its coverage data, see
# ../test-framework/coverage-exec.cpp.
COVERAGE_OBJ = $(OBJ)/coverage-exec.o
COVERAGE_LINK = -Wl,--wrap=execvp -Wl,--wrap=raise $(COVERAGE_OBJ)
endif

TOOL_FLAGS = -std=c++11 -I$(SRC)

# The harness and the tests, in tests/ and up to two levels
# below it. The sources of the test projects are not part of them.
TEST_SRCS := $(filter-out %/coverage-exec.cpp $(HERE)projects/%, \
               $(wildcard $(HERE)*.cpp $(HERE)*/*.cpp $(HERE)*/*/*.cpp))

FRAMEWORK_SRCS := $(filter-out %/coverage-exec.cpp, \
                    $(wildcard $(FRAMEWORK)/*.cpp))
# The helpers of the tests of common/: Python, openssl, the test PKI and
# provisioning profiles.
HARNESS := $(COMMON)/tests/harness
HARNESS_SRCS := $(HARNESS)/python.cpp $(HARNESS)/openssl.cpp \
                $(HARNESS)/certificates.cpp $(HARNESS)/profiles.cpp \
                $(HARNESS)/macho-fixtures.cpp
PYTHON ?= python3

TEST_BIN = $(OBJ)/unit-tests
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))
FRAMEWORK_OBJS = $(patsubst $(FRAMEWORK)/%.cpp,$(OBJ)/framework/%.o, \
                   $(FRAMEWORK_SRCS))
HARNESS_OBJS = $(patsubst $(HARNESS)/%.cpp,$(OBJ)/common-harness/%.o, \
                 $(HARNESS_SRCS))
TEST_OBJS = $(patsubst $(HERE)%.cpp,$(OBJ)/test/%.o,$(TEST_SRCS)) \
            $(FRAMEWORK_OBJS) $(HARNESS_OBJS) $(LIB_OBJS)

# The libraries of common/, built into common/obj/ with the flags of the tests.
# The test program stops at the first report of a sanitizer.
# Provisioning profiles and signing identities need all of the crypto module.
COMMON_MODULES = formats resources codesign crypto
COMMON_LIB_CXXFLAGS = $(COMMON_FLAGS) \
  $(if $(strip $(SANITIZE)),-fno-sanitize-recover=all)
include $(COMMON)/library.mk

PROGRAM_BIN = $(OBJ)/xc-project-build
PROGRAM_LINK = $(OBJ)/xcodebuild

.PHONY: all check clean codesign-tool productbuild-tool actool-tool FORCE
all: $(TEST_BIN) $(PROGRAM_BIN) $(PROGRAM_LINK) $(DATA)/.generated \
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

# Objects are rebuilt if the compiler or its flags change.
CONFIG = $(CXX)|$(CXX_ID)|$(SANITIZE)|$(OPTIMIZE)|$(COVERAGE)
# The text goes through the environment, so that the quotes in the defines do
# not matter.
$(OBJ)/.config: export UT_CONFIG = $(CONFIG)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_CONFIG" > $@

# A recipe is one line, so that V=1 prints each command as one line.
LIB_FLAGS = $(COMMON_FLAGS) $(TOOL_FLAGS) -I$(abspath $(ROOT)/..) \
            $(RECOVER)
TEST_FLAGS = $(COMMON_FLAGS) $(TOOL_FLAGS) -I$(HERE) \
             -I$(abspath $(ROOT)/..) \
             -DUT_COMMON_DIR='"$(COMMON)"' \
             -DUT_SOURCE_DIR='"$(ROOT)"' \
             -DUT_CODESIGN='"$(abspath $(ROOT)/../codesign)/codesign"' \
             -DUT_ACTOOL='"$(abspath $(ROOT)/../actool)/actool"' \
             -DUT_PRODUCTBUILD='"$(abspath $(ROOT)/../productbuild)/productbuild"' \
             -DUT_DATA_DIR='"$(DATA)"' $(RECOVER)

$(OBJ)/lib/%.o: $(SRC)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(LIB_FLAGS) -c -o $@ $<

$(OBJ)/test/%.o: $(HERE)%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(TEST_FLAGS) -c -o $@ $<

$(OBJ)/framework/%.o: $(FRAMEWORK)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(TEST_FLAGS) -c -o $@ $<

$(OBJ)/common-harness/%.o: $(HARNESS)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(TEST_FLAGS) -c -o $@ $<

# The test program stops at the first report of a sanitizer, so that a test
# cannot go on after undefined behavior.
ifneq ($(strip $(SANITIZE)),)
$(TEST_BIN): RECOVER = -fno-sanitize-recover=all
endif

ifneq ($(strip $(COVERAGE)),)
$(COVERAGE_OBJ): $(FRAMEWORK)/coverage-exec.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(COMMON_FLAGS) -std=c++11 -c -o $@ $<
endif

# The list of the objects and libraries, so that the programs are linked again
# when a source file is removed or another set of libraries is used (the
# library of another configuration is in another directory and may be older
# than the programs).
$(OBJ)/.objects: export UT_OBJECTS = $(TEST_OBJS) $(COMMON_LIBS) \
  $(COMMON_LIB_LIBS) $(LDFLAGS)
$(OBJ)/.objects: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_OBJECTS" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_OBJECTS" > $@

$(TEST_BIN): $(TEST_OBJS) $(COMMON_LIBS) $(COVERAGE_OBJ) $(OBJ)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(TEST_OBJS) $(COMMON_LIBS) \
	  $(COVERAGE_LINK) $(COMMON_LIB_LIBS) $(COMMON_LINK_AGAIN)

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

check: all
	$(TEST_BIN)

clean:
	rm -rf $(OBJ)

DEPS = $(TEST_OBJS:.o=.d) $(COVERAGE_OBJ:.o=.d) $(OBJ)/lib/main.d
-include $(DEPS)
