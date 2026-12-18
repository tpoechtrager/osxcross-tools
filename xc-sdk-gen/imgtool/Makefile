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
OBJ := $(HERE)obj

ifeq ($(origin CXX),default)
CXX := clang++
endif
CXXFLAGS =
LDFLAGS =

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

include $(ROOT)/third_party/xz/xz.mk

FLAGS = -std=c++11 -O2 -Wall -Wextra -MMD -MP -I$(SRC) -I$(ROOT)/.. \
        $(XZ_CPPFLAGS) $(THREAD_FLAGS)
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o)) \
           $(addprefix $(OBJ)/common/,$(COMMON_SRCS:.cpp=.o) $(THREAD_SRCS:.cpp=.o)) $(XZ_OBJS)

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all clean
all: $(OBJ)/image-tool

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

$(OBJ)/image-tool: $(OBJ)/main.o $(LIB_OBJS)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(FLAGS) -o $@ $^ $(XZ_LIBS) $(PLATFORM_LIBS)

clean:
	rm -rf $(OBJ)

-include $(shell find $(OBJ) -name '*.d' 2>/dev/null)
