# Builds and runs the tests of common/, the code that the tools share. The
# libraries are built as for the tools (library.mk), with the flags of the
# tests.
#
#   make              builds obj/unit-tests and the test data
#   make check        checks known-archives, build-info.sh and the choice of
#                     OpenSSL and Mbed TLS, and runs tests/run.sh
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
# The crypto backends are chosen as for the tools (see crypto/crypto.mk).

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE))
REPO := $(abspath $(ROOT)/..)
TESTS := $(HERE)tests/
# The test framework, shared with the other tools of the repository.
FRAMEWORK := $(REPO)/test-framework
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
include $(FRAMEWORK)/sanitizers.mk
OPTIMIZE ?= 1
PYTHON ?= python3
COVERAGE ?=

include $(ROOT)/sources.mk

# A short line per step, or with V=1 the whole command.
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

COMMON_FLAGS = -g -O$(OPTIMIZE) -Wall -Wextra -MD -MP $(THREAD_FLAGS) \
               $(LARGEFILE_FLAGS)
ifneq ($(strip $(SANITIZE)),)
COMMON_FLAGS += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer \
                -fno-sanitize-recover=all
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
               $(wildcard $(TESTS)*.cpp $(TESTS)*/*.cpp $(TESTS)*/*/*.cpp))
# The tests of the builtin crypto backend need it (builtin/sha.cpp is always
# built).
ifeq ($(BUILTIN),0)
TEST_SRCS := $(filter-out $(TESTS)crypto/builtin/%,$(TEST_SRCS))
endif

# The tests of the POSIX-only code (base/platform/lock.h and process.h).
ifneq ($(PLATFORM),posix)
TEST_SRCS := $(filter-out $(TESTS)base/platform/lock.cpp \
               $(TESTS)base/platform/process.cpp,$(TEST_SRCS))
endif

FRAMEWORK_SRCS := $(filter-out %/coverage-exec.cpp, \
                    $(wildcard $(FRAMEWORK)/*.cpp))

TEST_BIN = $(OBJ_ROOT)/unit-tests
FRAMEWORK_OBJS = $(patsubst $(FRAMEWORK)/%.cpp,$(OBJ)/framework/%.o, \
                   $(FRAMEWORK_SRCS))
TEST_OBJS = $(patsubst $(TESTS)%.cpp,$(OBJ)/test/%.o,$(TEST_SRCS)) \
            $(FRAMEWORK_OBJS)

COMMON_MODULES = formats resources codesign tls
COMMON_LIB_CXXFLAGS = $(COMMON_FLAGS)
include $(ROOT)/library.mk

.PHONY: all check clean FORCE
all: $(TEST_BIN) $(DATA)/.generated
	$(SANITIZER_WARNING)

# The test data is written by a script and its modules. It is written again
# if one of them changes, and it is not part of the repository.
$(DATA)/.generated: $(TESTS)scripts/gen-fixtures.py \
                    $(wildcard $(TESTS)scripts/fixtures/*.py) $(OBJ)/.config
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
LIB_FLAGS = $(COMMON_FLAGS) -std=c++11 -I$(REPO)
TEST_FLAGS = $(LIB_FLAGS) -DUT_COMMON_DIR='"$(ROOT)"' -DUT_SOURCE_DIR='"$(ROOT)"' \
             -DUT_DATA_DIR='"$(DATA)"'

$(OBJ)/test/%.o: $(TESTS)%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(TEST_FLAGS) -c -o $@ $<

$(OBJ)/framework/%.o: $(FRAMEWORK)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(TEST_FLAGS) -c -o $@ $<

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

# run.sh builds in a clean environment. The variables of the command line of
# make reach it through the environment.
check:
	PYTHON='$(PYTHON)' sh $(ROOT)/formats/known-archives/check-known-archives.sh
	CXX='$(CXX)' sh $(ROOT)/tests/scripts/check-build-info.sh
	CXX='$(CXX)' sh $(ROOT)/tests/scripts/check-shasum.sh
	CXX='$(CXX)' sh $(ROOT)/tests/scripts/check-openssl.sh
	CXX='$(CXX)' sh $(ROOT)/tests/scripts/check-tls.sh
	$(TESTS)run.sh

clean:
	rm -rf $(OBJ_ROOT)

-include $(TEST_OBJS:.o=.d) $(COVERAGE_OBJ:.o=.d)
