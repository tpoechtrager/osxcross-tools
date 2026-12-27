# Builds xc-project-build.
#
#   make                  builds ./xc-project-build and the link xcodebuild
#                         to it
#   make install          installs both into $(DESTDIR)$(PREFIX)/bin
#   make check            builds and runs the tests (tests/run.sh)
#   make fuzz             builds the libFuzzer targets of fuzz/ (needs Clang)
#   make clean
#
#   CXX, CXXFLAGS, LDFLAGS   the compiler and additional flags
#   PREFIX=<dir>             default: /usr/local
#   V=0                      print "CXX <file>" instead of the whole commands
#   PCH=0                    build without the precompiled header (see
#                            ../common/README.md)

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
COMMON := $(abspath $(ROOT)/../common)
OBJ := $(ROOT)/obj
PREFIX ?= /usr/local

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(shell command -v clang++ 2>/dev/null || echo g++)
endif

include $(ROOT)/sources.mk
include $(COMMON)/sources.mk

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

CXXFLAGS ?= -O2
ALL_FLAGS = -std=c++11 -Wall -Wextra -MD -MP -I$(ROOT)/src -I$(ROOT)/.. \
            $(THREAD_FLAGS) $(LARGEFILE_FLAGS) $(CXXFLAGS) \
            $(COMMON_PCH_FLAGS)
# trust.cpp is not in LIB_SRCS: the tests replace it.
OBJS = $(addprefix $(OBJ)/,$(LIB_SRCS:.cpp=.o) signing/trust.o main.o)

# The libraries of common/, built into common/obj/.
# Provisioning profiles and signing identities need all of the crypto module.
COMMON_MODULES = formats resources codesign crypto
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
PCH ?= 1
COMMON_PCH = $(PCH)
include $(COMMON)/library.mk

.PHONY: all link install check fuzz clean FORCE
all: $(ROOT)/xc-project-build link

include $(COMMON)/build-info.mk

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export XB_CONFIG = $(CXX)|$(CXX_ID)|$(ALL_FLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$XB_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$XB_CONFIG" > $@

$(OBJ)/%.o: $(ROOT)/src/%.cpp $(OBJ)/.config $(COMMON_PCH_FILE)
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(ALL_FLAGS) -c -o $@ $<

# Switching back to a cached library can make it older than the tool.
$(OBJ)/.link: export LINK_CONFIG = $(OBJS)|$(COMMON_LIBS)|$(COMMON_LIB_LIBS)|$(PLATFORM_LIBS)|$(LDFLAGS)
$(OBJ)/.link: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@

$(ROOT)/xc-project-build: $(OBJS) $(COMMON_LIBS) $(OBJ)/.link
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(COMMON_LIBS) \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

# Scripts and projects call xcodebuild. A link is a file of its own for make
# only through its target, so it is checked on every run; a file in its place,
# such as a program of an older build, is replaced.
link: $(ROOT)/xc-project-build
	@cd $(ROOT) && { [ -h xcodebuild ] && [ xcodebuild -ef xc-project-build ] \
	  || ln -sf xc-project-build xcodebuild; }

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp $(ROOT)/xc-project-build $(DESTDIR)$(PREFIX)/bin/xc-project-build
	ln -sf xc-project-build $(DESTDIR)$(PREFIX)/bin/xcodebuild

check:
	$(ROOT)/tests/run.sh

fuzz:
	$(MAKE) -C $(ROOT)/fuzz

clean:
	rm -rf $(OBJ) $(ROOT)/xc-project-build $(ROOT)/xcodebuild

-include $(OBJS:.o=.d)
