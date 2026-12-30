# The make rules of the tests of a program. Its Makefile includes this file
# after it has set the variables below; it adds rules of its own after the
# include.
#
#   make              builds obj/unit-tests
#   make check        builds and runs it
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
#   SANITIZE=...      sanitizers (default: address,undefined if they work,
#                     none on OpenBSD; see sanitizers.mk)
#   OPTIMIZE=...      the -O level (default: 1)
#   COVERAGE=1        build with Clang's source-based coverage; needs a Clang
#                     as CXX
#   V=1               print the whole commands instead of "CXX <file>"
#   PYTHON=...        the Python 3 of the tests (default: python3)
#   DATA=...          where the test data goes (default: obj/data)
#
# Required:
#
#   HERE              the directory of the tests, with the trailing slash
#   ROOT              the directory of the program, UT_SOURCE_DIR
#   SRC               the directory of its sources
#
# Optional. Those that name files or flags may be assigned with "=", to use
# variables of the files in TEST_INCLUDES:
#
#   TEST_INCLUDES     makefiles to include once CXX is known, such as lists of
#                     sources and rules of libraries
#   OBJ_SUBDIR        the directory of the objects below obj/ (default: one
#                     for each target of the compiler; empty: obj/ itself)
#   TOOL_FLAGS        the flags of the sources of the program and of the tests
#                     (default: -std=c++11 -I$(SRC))
#   TEST_DEFINES      further flags of the tests only
#   TEST_CXXFLAGS     further flags of all objects
#   LIB_SRCS          sources of the program, relative to SRC
#   TEST_LIB_OBJS     their objects in the test program (default: all)
#   TEST_SRCS         the sources of the tests (default: those in HERE and up
#                     to two levels below it)
#   HARNESS_SRCS      further sources of the tests, in HARNESS
#   TEST_LIBS         library files of the test program
#   TEST_LIB_LIBS     the system libraries that it needs
#   TEST_LINK_START   the start and the end of its link command
#   TEST_LINK_END
#   CONFIG_EXTRA      a change of it builds the objects again
#
# The test data is written by scripts/gen-fixtures.py, if there is one, into
# DATA. FIXTURES_DEPS adds files that it depends on.

FRAMEWORK := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
HOST_OS := $(shell uname -s)

# "make clean" alone does not ask the compiler.
UT_CLEAN_ONLY := $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(if $(UT_CLEAN_ONLY),g++,$(shell command -v clang++ 2>/dev/null || echo g++))
endif

# One directory of objects for each target of the compiler, so that a build with
# another compiler (MinGW after a Linux build, in the same tree) does not link
# the objects of the first. The programs and the data are in OBJ_ROOT.
OBJ_ROOT := $(HERE)obj
ifeq ($(origin OBJ_SUBDIR),undefined)
OBJ_SUBDIR := $(if $(UT_CLEAN_ONLY),,$(or $(strip $(shell $(CXX) -dumpmachine 2>/dev/null)),unknown))
endif
OBJ := $(OBJ_ROOT)$(if $(strip $(OBJ_SUBDIR)),/$(strip $(OBJ_SUBDIR)))
DATA ?= $(OBJ_ROOT)/data

include $(FRAMEWORK)/sanitizers.mk
OPTIMIZE ?= 1
PYTHON ?= python3
COVERAGE ?=

# A short line per step, or with V=1 the whole command.
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

COMMON_FLAGS = -g -O$(OPTIMIZE) -Wall -Wextra -MD -MP $(TEST_CXXFLAGS)
ifneq ($(strip $(SANITIZE)),)
COMMON_FLAGS += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer
endif

ifneq ($(strip $(COVERAGE)),)
COMMON_FLAGS += -fprofile-instr-generate -fcoverage-mapping
# execvp() and raise() end a process without writing its coverage data, see
# coverage-exec.cpp.
COVERAGE_OBJ = $(OBJ)/coverage-exec.o
COVERAGE_LINK = -Wl,--wrap=execvp -Wl,--wrap=raise $(COVERAGE_OBJ)
endif

TOOL_FLAGS ?= -std=c++11 -I$(SRC)
TEST_SRCS ?= $(filter-out %/coverage-exec.cpp, \
               $(wildcard $(HERE)*.cpp $(HERE)*/*.cpp $(HERE)*/*/*.cpp))
TEST_LIB_OBJS ?= $(LIB_OBJS)

include $(TEST_INCLUDES)

FRAMEWORK_SRCS := $(filter-out %/coverage-exec.cpp, \
                    $(wildcard $(FRAMEWORK)/*.cpp))

TEST_BIN = $(OBJ_ROOT)/unit-tests
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))
FRAMEWORK_OBJS = $(patsubst $(FRAMEWORK)/%.cpp,$(OBJ)/framework/%.o, \
                   $(FRAMEWORK_SRCS))
HARNESS_OBJS = $(patsubst $(HARNESS)/%.cpp,$(OBJ)/harness/%.o, \
                 $(HARNESS_SRCS))
TEST_OBJS = $(patsubst $(HERE)%.cpp,$(OBJ)/test/%.o,$(TEST_SRCS)) \
            $(FRAMEWORK_OBJS) $(HARNESS_OBJS) $(TEST_LIB_OBJS)

FIXTURES := $(wildcard $(HERE)scripts/gen-fixtures.py)

.PHONY: all check clean FORCE
all: $(TEST_BIN) $(if $(FIXTURES),$(DATA)/.generated)
	$(SANITIZER_WARNING)

# The test data is written again if the script, its modules or the objects'
# configuration change. It is not part of the repository.
ifneq ($(FIXTURES),)
$(DATA)/.generated: $(FIXTURES) $(wildcard $(HERE)scripts/fixtures/*.py) \
                    $(FIXTURES_DEPS) $(OBJ)/.config
	$(call show,GEN test fixtures in $(DATA))
	$(Q)rm -rf $(DATA) && $(PYTHON) -I $< --out $(DATA) >/dev/null || { echo "make: cannot run $(PYTHON) (3.4 or later) for the test data" >&2; exit 1; }
	@touch $@
endif

# Objects are rebuilt if the compiler or its flags change.
CONFIG = $(CXX)|$(shell LC_ALL=C $(CXX) --version 2>/dev/null)|$(SANITIZE)|$(OPTIMIZE)|$(DATA)|$(COVERAGE)|$(PYTHON)|$(CONFIG_EXTRA)
# The text goes through the environment, so that the quotes in the defines do
# not matter.
$(OBJ)/.config: export UT_CONFIG = $(CONFIG)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_CONFIG" > $@

# A recipe is one line, so that V=1 prints each command as one line.
LIB_FLAGS = $(COMMON_FLAGS) $(TOOL_FLAGS) -I$(abspath $(ROOT)/..) $(RECOVER)
TEST_FLAGS = $(COMMON_FLAGS) $(TOOL_FLAGS) -I$(HERE) \
             -I$(abspath $(ROOT)/..) $(TEST_DEFINES) \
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

ifneq ($(HARNESS),)
$(OBJ)/harness/%.o: $(HARNESS)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(TEST_FLAGS) -c -o $@ $<
endif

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
# than the programs). The file is not in the directory of the target: the test
# program of another target has the same path.
$(OBJ_ROOT)/.objects: export UT_OBJECTS = $(TEST_OBJS) $(TEST_LIBS) \
  $(TEST_LIB_LIBS) $(LDFLAGS)
$(OBJ_ROOT)/.objects: FORCE
	@mkdir -p $(OBJ_ROOT)
	@printf '%s\n' "$$UT_OBJECTS" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_OBJECTS" > $@

$(TEST_BIN): $(TEST_OBJS) $(TEST_LIBS) $(COVERAGE_OBJ) $(OBJ_ROOT)/.objects
	$(call show,LD  $(notdir $@))
	$(Q)$(TEST_LINK_START)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(TEST_OBJS) $(TEST_LIBS) $(COVERAGE_LINK) \
	  $(TEST_LIB_LIBS) $(TEST_LINK_END)

check: all
	$(TEST_BIN)

clean:
	rm -rf $(OBJ_ROOT)

-include $(TEST_OBJS:.o=.d) $(COVERAGE_OBJ:.o=.d)
