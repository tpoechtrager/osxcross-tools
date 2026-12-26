# Builds the libFuzzer targets of codesign. Not part of the normal build.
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
# The crypto backends are chosen as for codesign itself (see
# ../../common/crypto/crypto.mk).
#
# Running a target:
#
#   obj/fuzz-machosigning -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
#     obj/corpus/machosigning

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
COMMON := $(abspath $(ROOT)/../common)
OBJ := $(HERE)obj
PYTHON ?= python3

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := clang++
endif
SANITIZE ?= address,undefined
CXXFLAGS =
LDFLAGS =

include $(ROOT)/sources.mk
include $(COMMON)/sources.mk

TARGETS = entitlements superblob codedirectory machosigning dmg resources

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MD -MP -I$(SRC) -I$(ROOT)/.. \
        $(LARGEFILE_FLAGS) -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer -fno-sanitize-recover=all
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))

# The libraries of common/, built into common/obj/ with the flags of the
# targets.
COMMON_MODULES = codesign tls crypto
COMMON_LIB_CXXFLAGS = -g -O1 -fsanitize=fuzzer-no-link,$(SANITIZE) \
  -fno-omit-frame-pointer -fno-sanitize-recover=all
include $(COMMON)/library.mk

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all corpus clean FORCE
all: $(addprefix $(OBJ)/fuzz-,$(TARGETS))

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export FZ_CONFIG = $(CXX)|$(CXX_ID)|$(FLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$FZ_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$FZ_CONFIG" > $@

# The binaries are linked again if the list of the objects or libraries
# changes: a library that was kept may be older than them.
$(OBJ)/.link: export LINK_CONFIG = $(LIB_OBJS)|$(COMMON_LIBS)|$(COMMON_LIB_LIBS)
$(OBJ)/.link: FORCE
	@mkdir -p $(@D)
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@

$(OBJ)/lib/%.o: $(SRC)/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/target/%.o: $(HERE)fuzz.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX fuzz.cpp ($*))
	$(Q)$(CXX) $(FLAGS) -DFUZZ_TARGET_$(shell echo $* | tr a-z A-Z) -c -o $@ $<

$(OBJ)/fuzz-%: $(OBJ)/target/%.o $(LIB_OBJS) $(COMMON_LIBS) $(OBJ)/.link
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ $(filter-out %/.link,$^) \
	  $(COMMON_LIB_LIBS) $(COMMON_LINK_AGAIN)

corpus:
	@PYTHON='$(PYTHON)' '$(HERE)corpus.sh' '$(OBJ)' '$(ROOT)' $(TARGETS)

clean:
	rm -rf $(OBJ)

-include $(LIB_OBJS:.o=.d) $(addprefix $(OBJ)/target/,$(TARGETS:=.d))
