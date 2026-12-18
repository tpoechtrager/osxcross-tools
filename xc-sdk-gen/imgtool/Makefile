# Builds obj/image-tool, a program that reads disk images with src/image for
# the comparisons with real images (tests/scripts/compare-image.py). It is
# not installed and not part of the normal build.
#
#   make                 builds obj/image-tool
#   make clean
#
#   CXX=...              the compiler (default: clang++)
#   V=0                  print "CXX <file>" instead of the whole commands

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
COMMON := $(abspath $(ROOT)/../common)
OBJ_ROOT := $(HERE)obj

ifeq ($(origin CXX),default)
CXX := clang++
endif

# One directory of objects for each target of the compiler, so that a build with
# another compiler (MinGW after a Linux build, in the same tree) does not link
# the objects of the first. The programs and the data are in OBJ_ROOT.
OBJ_TARGET := $(or $(strip $(shell $(CXX) -dumpmachine 2>/dev/null)),unknown)
OBJ := $(OBJ_ROOT)/$(OBJ_TARGET)
CXXFLAGS =
LDFLAGS =

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

include $(ROOT)/third_party/xz/xz.mk
include $(ROOT)/third_party/libdeflate/libdeflate.mk
include $(ROOT)/third_party/bzip2/bzip2.mk

FLAGS = -std=c++11 -O2 -Wall -Wextra -MMD -MP -I$(SRC) -I$(ROOT)/.. \
        $(XZ_CPPFLAGS) $(LIBDEFLATE_CPPFLAGS) $(BZIP2_CPPFLAGS) $(THREAD_FLAGS)
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o)) \
           $(addprefix $(OBJ)/common/,$(COMMON_SRCS:.cpp=.o) $(THREAD_SRCS:.cpp=.o)) $(XZ_OBJS) \
           $(LIBDEFLATE_OBJS) $(BZIP2_OBJS)

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all clean
all: $(OBJ_ROOT)/image-tool

$(OBJ)/lib/%.o: $(SRC)/%.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/common/%.o: $(COMMON)/%.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/main.o: $(HERE)image-tool.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ_ROOT)/image-tool: $(OBJ)/main.o $(LIB_OBJS)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(FLAGS) -o $@ $^ $(XZ_LIBS) $(LIBDEFLATE_LIBS) \
	  $(BZIP2_LIBS) $(PLATFORM_LIBS)

clean:
	rm -rf $(OBJ_ROOT)

-include $(shell find $(OBJ) -name '*.d' 2>/dev/null)
