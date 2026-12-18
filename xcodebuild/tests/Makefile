# Builds the tests of xcodebuild.
#
#   make              builds obj/unit-tests, the xcodebuild binary for the
#                     program tests and the test data
#   make check        builds and runs everything
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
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
# obj/ of xcodebuild.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
# The test framework, shared with the other tools of the repository.
FRAMEWORK := $(abspath $(ROOT)/../test-framework)
# The code shared with the other tools of the repository.
COMMON := $(abspath $(ROOT)/../common)
OBJ := $(HERE)obj
DATA ?= $(OBJ)/data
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
PYTHON ?= python3
COVERAGE ?=

include $(ROOT)/config.mk
include $(COMMON)/sources.mk

# A short line per step, or with V=1 the whole command.
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

COMMON_FLAGS = -g -O$(OPTIMIZE) -Wall -Wextra -MMD -MP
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

XCODEBUILD_FLAGS = -std=c++11 -I$(SRC)

# The harness and the tests, in tests/ and up to two levels
# below it. The sources of the test projects are not part of them.
TEST_SRCS := $(filter-out %/coverage-exec.cpp $(HERE)projects/%, \
               $(wildcard $(HERE)*.cpp $(HERE)*/*.cpp $(HERE)*/*/*.cpp))

FRAMEWORK_SRCS := $(filter-out %/coverage-exec.cpp, \
                    $(wildcard $(FRAMEWORK)/*.cpp))

TEST_BIN = $(OBJ)/unit-tests
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))
FRAMEWORK_OBJS = $(patsubst $(FRAMEWORK)/%.cpp,$(OBJ)/framework/%.o, \
                   $(FRAMEWORK_SRCS))
TEST_OBJS = $(patsubst $(HERE)%.cpp,$(OBJ)/test/%.o,$(TEST_SRCS)) \
            $(FRAMEWORK_OBJS) $(LIB_OBJS)

# The libraries of common/, built into common/obj/ with the flags of the tests.
# The test program stops at the first report of a sanitizer.
COMMON_LIB_CXXFLAGS = $(COMMON_FLAGS) \
  $(if $(strip $(SANITIZE)),-fno-sanitize-recover=all)
include $(COMMON)/library.mk

XCODEBUILD_BIN = $(OBJ)/xcodebuild

.PHONY: all check clean FORCE
all: $(TEST_BIN) $(XCODEBUILD_BIN) $(DATA)/.generated

# The test data is written by a script and its modules. It is written again
# if one of them changes, and it is not part of the repository.
$(DATA)/.generated: $(HERE)scripts/gen-fixtures.py \
                    $(wildcard $(HERE)scripts/fixtures/*.py) $(OBJ)/.config
	$(call show,GEN test fixtures in $(DATA))
	$(Q)rm -rf $(DATA) && $(PYTHON) -I $< --out $(DATA) >/dev/null || { echo "make: cannot run $(PYTHON) (3.4 or later) for the test data" >&2; exit 1; }
	@touch $@

# Objects are rebuilt if the compiler or its flags change.
CONFIG = $(CXX)|$(SANITIZE)|$(OPTIMIZE)|$(DATA)|$(COVERAGE)|$(PYTHON)
# The text goes through the environment, so that the quotes in the defines do
# not matter.
$(OBJ)/.config: export UT_CONFIG = $(CONFIG)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_CONFIG" > $@

# A recipe is one line, so that V=1 prints each command as one line.
LIB_FLAGS = $(COMMON_FLAGS) $(XCODEBUILD_FLAGS) -I$(abspath $(ROOT)/..) \
            $(RECOVER)
TEST_FLAGS = $(COMMON_FLAGS) $(XCODEBUILD_FLAGS) -I$(HERE) \
             -I$(abspath $(ROOT)/..) \
             -DUT_SOURCE_DIR='"$(ROOT)"' -DUT_DATA_DIR='"$(DATA)"' $(RECOVER)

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

# The list of the objects, so that the test program is linked again when a
# source file is removed.
$(OBJ)/.objects: export UT_OBJECTS = $(TEST_OBJS)
$(OBJ)/.objects: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_OBJECTS" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_OBJECTS" > $@

$(TEST_BIN): $(TEST_OBJS) $(COMMON_LIBS) $(COVERAGE_OBJ) $(OBJ)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(COMMON_FLAGS) -o $@ $(TEST_OBJS) $(COMMON_LIBS) $(COVERAGE_LINK)

# The program that the tests in tests/program/ run.
$(XCODEBUILD_BIN): $(LIB_OBJS) $(OBJ)/lib/main.o $(COMMON_LIBS) $(COVERAGE_OBJ)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(COMMON_FLAGS) -o $@ $(LIB_OBJS) $(OBJ)/lib/main.o $(COMMON_LIBS) \
	  $(COVERAGE_LINK)

check: all
	$(TEST_BIN)

clean:
	rm -rf $(OBJ)

DEPS = $(TEST_OBJS:.o=.d) $(COVERAGE_OBJ:.o=.d) $(OBJ)/lib/main.d
-include $(DEPS)
