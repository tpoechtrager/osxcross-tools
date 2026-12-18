# Builds the libFuzzer targets of xc-sdk-gen. Not part of the normal build.
#
#   make                 builds obj/fuzz-<target> for every target
#   make corpus          writes the start corpus of every target into
#                        obj/corpus/<target>/ (see corpus.sh)
#   make clean
#
#   CXX=...              a clang++ with libFuzzer (default: clang++)
#   SANITIZE=...         default: address,undefined
#   V=0                  print "CXX <file>" instead of the whole commands
#
# liblzma, libdeflate and libbz2 are built as for xc-sdk-gen itself, without the
# sanitizers.
#
# Running a target:
#
#   obj/fuzz-udif -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
#     obj/corpus/udif

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
COMMON := $(abspath $(ROOT)/../common)
OBJ_ROOT := $(HERE)obj
PYTHON ?= python3

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := clang++
endif

# One directory of objects for each target of the compiler, so that a build with
# another compiler (MinGW after a Linux build, in the same tree) does not link
# the objects of the first. The programs and the data are in OBJ_ROOT.
OBJ_TARGET := $(or $(strip $(shell $(CXX) -dumpmachine 2>/dev/null)),unknown)
OBJ := $(OBJ_ROOT)/$(OBJ_TARGET)
SANITIZE ?= address,undefined
CXXFLAGS =
LDFLAGS =

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

TARGETS = xz adc udif hfsplus xar pbzx cpio

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

include $(ROOT)/third_party/xz/xz.mk
include $(ROOT)/third_party/libdeflate/libdeflate.mk
include $(ROOT)/third_party/bzip2/bzip2.mk

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MMD -MP -I$(SRC) -I$(ROOT)/.. \
        $(XZ_CPPFLAGS) $(LIBDEFLATE_CPPFLAGS) $(BZIP2_CPPFLAGS) $(THREAD_FLAGS) -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer -fno-sanitize-recover=all
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o)) \
           $(XZ_OBJS) $(LIBDEFLATE_OBJS) $(BZIP2_OBJS)

# The libraries of common/, built into common/obj/ with the flags of the
# targets.
COMMON_LIB_CXXFLAGS = -g -O1 -fsanitize=fuzzer-no-link,$(SANITIZE) \
  -fno-omit-frame-pointer -fno-sanitize-recover=all
include $(COMMON)/library.mk

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all corpus clean
all: $(addprefix $(OBJ_ROOT)/fuzz-,$(TARGETS))

# The targets with a source file of their own: fuzz-<name>.cpp.
OWN_TARGETS = aea aar xml partitions sdk tool
all: $(addprefix $(OBJ_ROOT)/fuzz-,$(OWN_TARGETS))

$(addprefix $(OBJ)/target/,$(OWN_TARGETS:=.o)): $(OBJ)/target/%.o: $(HERE)fuzz-%.cpp
	@mkdir -p $(@D)
	$(call show,CXX fuzz-$*.cpp)
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/lib/%.o: $(SRC)/%.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/target/%.o: $(HERE)fuzz.cpp
	@mkdir -p $(@D)
	$(call show,CXX fuzz.cpp ($*))
	$(Q)$(CXX) $(FLAGS) -DFUZZ_TARGET_$(shell echo $* | tr a-z A-Z) -c -o $@ $<

$(OBJ_ROOT)/fuzz-%: $(OBJ)/target/%.o $(LIB_OBJS) $(COMMON_LIBS)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ $^ $(XZ_LIBS) \
	  $(LIBDEFLATE_LIBS) $(BZIP2_LIBS) $(PLATFORM_LIBS)

corpus:
	@PYTHON='$(PYTHON)' '$(HERE)corpus.sh' '$(OBJ_ROOT)' '$(ROOT)' $(TARGETS)
	@PYTHON='$(PYTHON)' '$(HERE)corpus-aea.sh' '$(OBJ_ROOT)' '$(ROOT)'

clean:
	rm -rf $(OBJ_ROOT)

-include $(LIB_OBJS:.o=.d) $(addprefix $(OBJ)/target/,$(TARGETS:=.d) $(OWN_TARGETS:=.d))
