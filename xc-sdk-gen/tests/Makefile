# Builds the tests of xc-sdk-gen.
#
#   make              builds obj/unit-tests and the test data
#   make check        builds and runs everything
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
#   CC=...            the C compiler for liblzma (default: from CXX)
#   SANITIZE=...      sanitizers (default: address,undefined; none on OpenBSD)
#   OPTIMIZE=...      the -O level (default: 1)
#   COVERAGE=1        build with Clang's source-based coverage; needs a Clang
#                     as CXX
#   V=1               print the whole commands instead of "CXX <file>"
#   PYTHON=...        the Python 3 that writes the test data (default:
#                     python3)
#   DATA=...          where the test data goes (default: obj/data)
#
# Everything is built into tests/obj/, with the sanitizers, and not into the
# obj/ of xc-sdk-gen. The libraries of ../common/ are built into common/obj/
# with the sanitizers; liblzma is built without them.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
# The test framework, shared with the other tools of the repository.
FRAMEWORK := $(abspath $(ROOT)/../test-framework)
# The code shared with the other tools of the repository.
COMMON := $(abspath $(ROOT)/../common)
OBJ_ROOT := $(HERE)obj
DATA ?= $(OBJ_ROOT)/data
HOST_OS := $(shell uname -s)

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(shell command -v clang++ 2>/dev/null || echo g++)
endif

# One directory of objects for each target of the compiler, so that a build with
# another compiler (MinGW after a Linux build, in the same tree) does not link
# the objects of the first. The programs and the data are in OBJ_ROOT.
OBJ_TARGET := $(or $(strip $(shell $(CXX) -dumpmachine 2>/dev/null)),unknown)
OBJ := $(OBJ_ROOT)/$(OBJ_TARGET)
ifeq ($(HOST_OS),OpenBSD)
SANITIZE ?=
else
SANITIZE ?= address,undefined
endif
OPTIMIZE ?= 1
PYTHON ?= python3
COVERAGE ?=

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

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

# The harness and the tests, in tests/ and up to two levels below it.
TEST_SRCS := $(filter-out %/coverage-exec.cpp, \
               $(wildcard $(HERE)*.cpp $(HERE)*/*.cpp $(HERE)*/*/*.cpp))
FRAMEWORK_SRCS := $(filter-out %/coverage-exec.cpp, \
                    $(wildcard $(FRAMEWORK)/*.cpp))
# The helpers of the tests of common/ (fixtures, Python, sinks).
HARNESS := $(COMMON)/tests/harness
HARNESS_SRCS := $(wildcard $(HARNESS)/*.cpp)

TEST_BIN = $(OBJ_ROOT)/unit-tests
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))
FRAMEWORK_OBJS = $(patsubst $(FRAMEWORK)/%.cpp,$(OBJ)/framework/%.o, \
                   $(FRAMEWORK_SRCS))
HARNESS_OBJS = $(patsubst $(HARNESS)/%.cpp,$(OBJ)/common-harness/%.o, \
                 $(HARNESS_SRCS))
TEST_OBJS = $(patsubst $(HERE)%.cpp,$(OBJ)/test/%.o,$(TEST_SRCS)) \
            $(FRAMEWORK_OBJS) $(HARNESS_OBJS) $(LIB_OBJS)

# The libraries of common/, built into common/obj/ with the flags of the tests.
# The test program stops at the first report of a sanitizer.
COMMON_MODULES = formats codesign
COMMON_LIB_CXXFLAGS = $(COMMON_FLAGS) \
  $(if $(strip $(SANITIZE)),-fno-sanitize-recover=all)
include $(COMMON)/library.mk

.PHONY: all check clean FORCE
all: $(TEST_BIN) $(DATA)/.generated

# The test data is written by a script and its modules. It is written again
# if one of them changes, and it is not part of the repository.
$(DATA)/.generated: $(HERE)scripts/gen-fixtures.py \
                    $(wildcard $(HERE)scripts/fixtures/*.py) \
                    $(wildcard $(COMMON)/tests/scripts/fixtures/*.py) \
                    $(OBJ)/.config
	$(call show,GEN test fixtures in $(DATA))
	$(Q)rm -rf $(DATA) && $(PYTHON) -I $< --out $(DATA) >/dev/null || { echo "make: cannot run $(PYTHON) (3.4 or later) for the test data" >&2; exit 1; }
	@touch $@

# Objects are rebuilt if the compiler or its flags change.
CONFIG = $(CXX)|$(CXX_ID)|$(SANITIZE)|$(OPTIMIZE)|$(DATA)|$(COVERAGE)|$(PYTHON)
# The text goes through the environment, so that the quotes in the defines do
# not matter.
$(OBJ)/.config: export UT_CONFIG = $(CONFIG)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_CONFIG" > $@

# A recipe is one line, so that V=1 prints each command as one line.
LIB_FLAGS = $(COMMON_FLAGS) -std=c++11 -I$(SRC) -I$(abspath $(ROOT)/..) \
            $(THREAD_FLAGS) $(RECOVER)
TEST_FLAGS = $(COMMON_FLAGS) -std=c++11 -I$(SRC) -I$(HERE) \
             -I$(abspath $(ROOT)/..) $(THREAD_FLAGS) \
             -DUT_COMMON_DIR='"$(COMMON)"' -DUT_SOURCE_DIR='"$(ROOT)"' -DUT_DATA_DIR='"$(DATA)"' $(RECOVER)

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

# The list of the objects and libraries, so that the test program is linked
# again when a source file is removed or another set of libraries is used (the
# library of another configuration, such as LZFSE=1, is in another directory
# and may be older than the program). The file is not in obj/<target>/: the
# test program of another target has the same path.
$(OBJ_ROOT)/.objects: export UT_OBJECTS = $(TEST_OBJS) $(COMMON_LIBS) \
  $(COMMON_LIB_LIBS) $(LDFLAGS)
$(OBJ_ROOT)/.objects: FORCE
	@mkdir -p $(OBJ_ROOT)
	@printf '%s\n' "$$UT_OBJECTS" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_OBJECTS" > $@

$(TEST_BIN): $(TEST_OBJS) $(COMMON_LIBS) $(COVERAGE_OBJ) $(OBJ_ROOT)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(TEST_OBJS) $(COMMON_LIBS) $(COVERAGE_LINK) \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

check: all
	$(TEST_BIN)

clean:
	rm -rf $(OBJ_ROOT)

DEPS = $(TEST_OBJS:.o=.d) $(COVERAGE_OBJ:.o=.d)
-include $(DEPS)
