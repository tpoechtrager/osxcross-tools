# Builds the libFuzzer target of xc-unpack (the targets of the file formats
# are in ../../common/fuzz). Not part of the normal build.
#
#   make                 builds obj/fuzz-<target> for every target
#   make corpus          writes the start corpus of every target into
#                        obj/corpus/<target>/ (see corpus.sh)
#   make clean
#
#   CXX=...              a clang++ with libFuzzer (default: clang++)
#   SANITIZE=...         default: address,undefined
#   LZFSE=1              with the LZFSE library, as for xc-unpack itself
#   V=0                  print "CXX <file>" instead of the whole commands
#
# The libraries of common/ are built into common/obj/ with the flags of the
# targets; liblzma, libdeflate and libbz2 are built as for xc-unpack itself,
# without the sanitizers.
#
# Running a target:
#
#   obj/fuzz-tool -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
#     obj/corpus/tool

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
include $(COMMON)/compiler.mk
OBJ_TARGET := $(or $(strip $(TARGET_MACHINE)),unknown)
OBJ := $(OBJ_ROOT)/$(OBJ_TARGET)
SANITIZE ?= address,undefined
CXXFLAGS =
LDFLAGS =

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

# The targets, each with a source file of its own: fuzz-<name>.cpp.
OWN_TARGETS = tool

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MD -MP -I$(SRC) -I$(ROOT)/.. \
        $(THREAD_FLAGS) $(LARGEFILE_FLAGS) \
        -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer -fno-sanitize-recover=all
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))

# The libraries of common/, built into common/obj/ with the flags of the
# targets.
COMMON_MODULES = formats
COMMON_LIB_CXXFLAGS = -g -O1 -fsanitize=fuzzer-no-link,$(SANITIZE) \
  -fno-omit-frame-pointer -fno-sanitize-recover=all
include $(COMMON)/library.mk

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all corpus clean FORCE
all: $(addprefix $(OBJ_ROOT)/fuzz-,$(OWN_TARGETS))

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export FZ_CONFIG = $(CXX)|$(CXX_ID)|$(FLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$FZ_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$FZ_CONFIG" > $@

# The binaries are linked again if the list of the objects or libraries
# changes: a library that was kept may be older than them.
$(OBJ_ROOT)/.link: export LINK_CONFIG = $(LIB_OBJS)|$(COMMON_LIBS)|$(COMMON_LIB_LIBS)|$(PLATFORM_LIBS)
$(OBJ_ROOT)/.link: FORCE
	@mkdir -p $(@D)
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@

$(addprefix $(OBJ)/target/,$(OWN_TARGETS:=.o)): $(OBJ)/target/%.o: $(HERE)fuzz-%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX fuzz-$*.cpp)
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/lib/%.o: $(SRC)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ_ROOT)/fuzz-%: $(OBJ)/target/%.o $(LIB_OBJS) $(COMMON_LIBS) $(OBJ_ROOT)/.link
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ $(filter-out %/.link,$^) \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

corpus:
	@PYTHON='$(PYTHON)' '$(HERE)corpus.sh' '$(OBJ_ROOT)' '$(ROOT)'

clean:
	rm -rf $(OBJ_ROOT)

-include $(LIB_OBJS:.o=.d) $(addprefix $(OBJ)/target/,$(OWN_TARGETS:=.d))
