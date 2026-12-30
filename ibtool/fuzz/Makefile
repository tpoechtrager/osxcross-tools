# Builds the libFuzzer target of ibtool. Not part of the normal build.
#
#   make                 builds obj/fuzz-document
#   make corpus          copies the documents of tests/data into obj/corpus/
#   make clean
#
#   CXX=...              a clang++ with libFuzzer (default: clang++)
#   SANITIZE=...         default: address,undefined
#
# Running it:
#
#   obj/fuzz-document -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
#     obj/corpus

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
COMMON := $(abspath $(ROOT)/../common)
OBJ_ROOT := $(HERE)obj

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := clang++
endif

include $(COMMON)/compiler.mk
OBJ := $(OBJ_ROOT)/$(or $(strip $(TARGET_MACHINE)),unknown)
SANITIZE ?= address,undefined
CXXFLAGS =
LDFLAGS =

include $(COMMON)/sources.mk
include $(ROOT)/sources.mk

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

# The libraries of common/, built into common/obj/ with the flags of the
# target.
COMMON_MODULES = resources
COMMON_LIB_CXXFLAGS = -g -O1 -fsanitize=fuzzer-no-link,$(SANITIZE) \
  -fno-omit-frame-pointer -fno-sanitize-recover=all
include $(COMMON)/library.mk

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MD -MP -I$(ROOT)/src -I$(ROOT)/.. \
        $(THREAD_FLAGS) $(LARGEFILE_FLAGS) \
        -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer -fno-sanitize-recover=all

OBJS = $(addprefix $(OBJ)/src/,$(LIB_SRCS:.cpp=.o)) $(OBJ)/fuzz-document.o

.PHONY: all corpus clean FORCE
all: $(OBJ_ROOT)/fuzz-document

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export FZ_CONFIG = $(CXX)|$(CXX_ID)|$(FLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$FZ_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$FZ_CONFIG" > $@

$(OBJ)/src/%.o: $(ROOT)/src/%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/%.o: $(HERE)%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ_ROOT)/fuzz-document: $(OBJS) $(COMMON_LIBS)
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ $^ \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

corpus:
	mkdir -p $(OBJ_ROOT)/corpus
	for file in $(ROOT)/tests/data/*/*.xib $(ROOT)/tests/data/*/*.storyboard; do \
	  cp $$file $(OBJ_ROOT)/corpus/`basename $$file` || exit 1; \
	done

clean:
	rm -rf $(OBJ_ROOT)

-include $(OBJS:.o=.d)
