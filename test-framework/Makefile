# Builds the tests of the test framework itself (tests/framework.cpp).
# codesign and xc-project-build build the framework into their own tests.
#
#   make              builds obj/self-tests
#   make check        builds and runs them
#   make clean
#
#   CXX=...           the C++ compiler (default: clang++, else g++)
#   SANITIZE=...      sanitizers (default: address,undefined if they work,
#                     none on OpenBSD; see sanitizers.mk)
#   OPTIMIZE=...      the -O level (default: 1)
#   V=1               print the whole commands instead of "CXX <file>"

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE))
OBJ := $(HERE)obj
HOST_OS := $(shell uname -s)

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(shell command -v clang++ 2>/dev/null || echo g++)
endif
include $(HERE)sanitizers.mk
OPTIMIZE ?= 1

Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

COMMON_FLAGS = -g -O$(OPTIMIZE) -Wall -Wextra -MD -MP
ifneq ($(strip $(SANITIZE)),)
COMMON_FLAGS += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer \
                -fno-sanitize-recover=all
endif

FLAGS = $(COMMON_FLAGS) -std=c++11 -I$(abspath $(ROOT)/..) \
        -DUT_SOURCE_DIR='"$(ROOT)"' -DUT_DATA_DIR='"$(OBJ)/data"'

SRCS := $(filter-out %/coverage-exec.cpp,$(wildcard $(HERE)*.cpp)) \
        $(HERE)tests/framework.cpp
OBJS = $(patsubst $(HERE)%.cpp,$(OBJ)/%.o,$(SRCS))
BIN = $(OBJ)/self-tests

.PHONY: all check clean FORCE
all: $(BIN)
	$(SANITIZER_WARNING)

# Objects are rebuilt if the compiler or its flags change.
CONFIG = $(CXX)|$(shell LC_ALL=C $(CXX) --version 2>/dev/null)|$(SANITIZE)|$(OPTIMIZE)
$(OBJ)/.config: export UT_CONFIG = $(CONFIG)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$UT_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$UT_CONFIG" > $@

$(OBJ)/%.o: $(HERE)%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(BIN): $(OBJS)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ $(OBJS)

check: all
	$(BIN)

clean:
	rm -rf $(OBJ)

-include $(OBJS:.o=.d)
