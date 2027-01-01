# Builds the tests of ibtool.
#
#   make              builds obj/unit-tests, obj/nib-compare, obj/nib-text and
#                     obj/storyboard-model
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
# obj/ of ibtool. The libraries of ../common/ are built into common/obj/
# with the sanitizers.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
COMMON_MODULES = resources
# The corpus script is tested with Python 3.
HARNESS_SRCS = $(HARNESS)/python.cpp
# The programs in tools/ have a main() of their own.
TEST_SRCS := $(filter-out $(HERE)tools/%, \
               $(wildcard $(HERE)*.cpp $(HERE)*/*.cpp $(HERE)*/*/*.cpp))
include $(ROOT)/../common/tool-tests.mk

TOOLS = $(OBJ_ROOT)/nib-compare $(OBJ_ROOT)/nib-text \
  $(OBJ_ROOT)/storyboard-model
TOOL_OBJS = $(OBJ)/test/harness/nib-model.o $(OBJ)/test/harness/nib-text.o \
  $(TEST_LIB_OBJS)
TOOL_LINK = $(TEST_LINK_START)$(CXX) $(COMMON_FLAGS) $(LDFLAGS) -o $@ \
  $(filter %.o,$^) $(TEST_LIBS) $(TEST_LIB_LIBS) $(TEST_LINK_END)

all: $(TOOLS)

$(OBJ_ROOT)/nib-compare: $(OBJ)/test/tools/nib-compare.o \
  $(OBJ)/test/harness/compare.o $(OBJ)/test/harness/frames.o \
  $(OBJ)/test/harness/storages.o $(OBJ)/test/harness/outlet-order.o \
  $(TOOL_OBJS) $(TEST_LIBS)
	$(call show,LD  $(notdir $@))
	$(Q)$(TOOL_LINK)

$(OBJ_ROOT)/nib-text: $(OBJ)/test/tools/nib-text.o \
  $(OBJ)/test/harness/compare.o $(OBJ)/test/harness/frames.o \
  $(OBJ)/test/harness/storages.o $(OBJ)/test/harness/outlet-order.o \
  $(TOOL_OBJS) $(TEST_LIBS)
	$(call show,LD  $(notdir $@))
	$(Q)$(TOOL_LINK)

$(OBJ_ROOT)/storyboard-model: $(OBJ)/test/tools/storyboard-model.o \
  $(OBJ)/test/harness/model-lines.o $(TEST_LIB_OBJS) $(TEST_LIBS)
	$(call show,LD  $(notdir $@))
	$(Q)$(TOOL_LINK)

-include $(OBJ)/test/tools/nib-compare.d $(OBJ)/test/tools/nib-text.d \
  $(OBJ)/test/tools/storyboard-model.d
