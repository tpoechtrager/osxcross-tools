# Builds the libFuzzer targets of xc-project-build. Not part of the normal build.
#
#   make                 builds obj/fuzz-<target> for every target
#   make corpus          copies the matching files of tests/projects/ into
#                        obj/corpus/<target>/ as the start corpus. It also
#                        writes obj/corpus/for-common/ as seeds for targets
#                        of common/fuzz: project files for openstep,
#                        property lists for plist, and property lists,
#                        schemes and workspaces for xml
#   make clean
#
#   CXX=...              a clang++ with libFuzzer (default: clang++)
#   SANITIZE=...         default: address,undefined
#   V=1                  print the whole commands
#
# Running a target:
#
#   obj/fuzz-xcconfig -max_total_time=300 obj/corpus/xcconfig

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
ROOT := $(abspath $(HERE)..)
SRC := $(ROOT)/src
COMMON := $(abspath $(ROOT)/../common)
OBJ := $(HERE)obj

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := clang++
endif
SANITIZE ?= address,undefined

include $(ROOT)/sources.mk
include $(COMMON)/sources.mk

TARGETS = project scheme workspace xcconfig expand options

Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MD -MP -I$(SRC) -I$(ROOT)/.. \
        $(LARGEFILE_FLAGS) -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer \
        -fno-sanitize-recover=all
LIB_OBJS = $(addprefix $(OBJ)/lib/,$(LIB_SRCS:.cpp=.o) signing/trust.o)

# The libraries of common/, built into common/obj/ with the flags of the
# targets.
# Provisioning profiles and signing identities need all of the crypto module.
COMMON_MODULES = formats resources codesign crypto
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
	$(Q)$(COMMON_LINK)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ \
	  $(filter-out %/.link,$^) $(COMMON_LIB_LIBS) $(COMMON_LINK_AGAIN)

# Each file is copied to the targets that read its format.
PROJECTS = $(ROOT)/tests/projects
corpus:
	@for t in $(TARGETS) for-common/openstep for-common/plist \
	  for-common/xml; do \
	  mkdir -p $(OBJ)/corpus/$$t; done
	@n=0; for f in $$(find $(PROJECTS) -name project.pbxproj); do \
	  n=$$((n+1)); cp $$f $(OBJ)/corpus/project/$$n; \
	  cp $$f $(OBJ)/corpus/for-common/openstep/$$n; done
	@n=0; for f in $$(find $(PROJECTS) -name '*.xcconfig'); do \
	  n=$$((n+1)); cp $$f $(OBJ)/corpus/xcconfig/$$n; \
	  cp $$f $(OBJ)/corpus/expand/$$n; done
	@n=0; for f in $$(find $(PROJECTS) -name '*.plist' -o -name '*.entitlements'); do \
	  n=$$((n+1)); cp $$f $(OBJ)/corpus/for-common/plist/$$n; \
	  cp $$f $(OBJ)/corpus/for-common/xml/p$$n; done
	@n=0; for f in $$(find $(PROJECTS) -name '*.xcscheme'); do \
	  n=$$((n+1)); cp $$f $(OBJ)/corpus/scheme/$$n; \
	  cp $$f $(OBJ)/corpus/for-common/xml/s$$n; done
	@n=0; for f in $$(find $(PROJECTS) -name contents.xcworkspacedata); do \
	  n=$$((n+1)); cp $$f $(OBJ)/corpus/workspace/$$n; \
	  cp $$f $(OBJ)/corpus/for-common/xml/w$$n; done
	@printf '%s\n' -project a.xcodeproj -target t -configuration Debug \
	  -sdk macosx ARCHS=arm64 build > $(OBJ)/corpus/options/1
	@printf '%s\n' -workspace a.xcworkspace -scheme s -showBuildSettings \
	  -json > $(OBJ)/corpus/options/2
	@printf '%s\n' -list -xcconfig a.xcconfig -jobs 4 -dry-run -destination \
	  generic/platform=macOS clean build > $(OBJ)/corpus/options/3
	@for t in $(TARGETS); do echo "  $$t: $$(ls $(OBJ)/corpus/$$t | wc -l) files"; done

clean:
	rm -rf $(OBJ)

-include $(LIB_OBJS:.o=.d) $(addprefix $(OBJ)/target/,$(TARGETS:=.d))
