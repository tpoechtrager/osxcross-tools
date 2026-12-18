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
#   obj/fuzz-der -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
#     obj/corpus/der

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

include $(ROOT)/config.mk
include $(COMMON)/sources.mk

TARGETS = der x509 pkcs12 cms requirements entitlements superblob \
          codedirectory macho dmg resources http regex

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MMD -MP -I$(SRC) -I$(ROOT)/.. \
        -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer -fno-sanitize-recover=all
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o))

# The libraries of common/, built into common/obj/ with the flags of the
# targets.
COMMON_MODULES = codesign crypto
COMMON_LIB_CXXFLAGS = -g -O1 -fsanitize=fuzzer-no-link,$(SANITIZE) \
  -fno-omit-frame-pointer -fno-sanitize-recover=all
include $(COMMON)/library.mk

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all corpus clean
all: $(addprefix $(OBJ)/fuzz-,$(TARGETS))

$(OBJ)/lib/%.o: $(SRC)/%.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/target/%.o: $(HERE)fuzz.cpp
	@mkdir -p $(@D)
	$(call show,CXX fuzz.cpp ($*))
	$(Q)$(CXX) $(FLAGS) -DFUZZ_TARGET_$(shell echo $* | tr a-z A-Z) -c -o $@ $<

$(OBJ)/fuzz-%: $(OBJ)/target/%.o $(LIB_OBJS) $(COMMON_LIBS)
	$(call show,LD  $(notdir $@))
	$(Q)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ $^ $(COMMON_LIB_LIBS)

corpus:
	@PYTHON='$(PYTHON)' '$(HERE)corpus.sh' '$(OBJ)' '$(ROOT)' $(TARGETS)

clean:
	rm -rf $(OBJ)

-include $(LIB_OBJS:.o=.d) $(addprefix $(OBJ)/target/,$(TARGETS:=.d))
