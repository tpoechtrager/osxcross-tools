# Builds the libraries of common/ for a tool, its tests or its fuzz targets.
# Included by their Makefiles after CXX is set:
#
#   COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
#   include $(COMMON)/library.mk
#   program: $(OBJS) $(COMMON_LIBS)
#           $(CXX) ... -o $@ $(OBJS) $(COMMON_LIBS) <other libraries>
#
# Input variables:
#
#   COMMON_MODULES        the modules the tool uses; the modules they depend
#                         on are added (default: common)
#   COMMON_LIB_CXXFLAGS   the optimization, debug, sanitizer and coverage flags
#                         of the objects; -std, the warnings and the include
#                         path are added here
#   CXX, V
#
# Output variables:
#
#   COMMON_LIBS           the library files in link order: a module before the
#                         modules it depends on
#
# Each library is built by a make of its own (library-build.mk) into
# common/obj/<target of CXX>/<key>/, where the key is a checksum of the
# compiler, the flags and the source list. Tools with the same compiler and
# flags share the objects; another compiler or other flags get a directory of
# their own, so that nothing is linked twice or rebuilt by every switch. The
# make of the library decides what to compile from its own .d files, so the
# library files depend on FORCE: a tool links again only if the file changed.
#
# The modules:
#
#   common   plist/, util/ and platform/ (libosxcross-tools-common.a)

# The rules below must not become the default goal of the including Makefile.
COMMON_LIB_GOAL := $(.DEFAULT_GOAL)

COMMON_LIB_HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
COMMON_LIB_REPO := $(abspath $(COMMON_LIB_HERE)..)

include $(COMMON_LIB_HERE)sources.mk

# All modules in link order, and the modules that each one needs.
COMMON_LIB_ORDER = common
COMMON_LIB_DEPS_common =

COMMON_MODULES ?= common
common_lib_closure = $(foreach m,$(1),$(m) $(call common_lib_closure,$(COMMON_LIB_DEPS_$(m))))
COMMON_LIB_UNKNOWN := $(filter-out $(COMMON_LIB_ORDER),$(COMMON_MODULES))
ifneq ($(COMMON_LIB_UNKNOWN),)
$(error unknown common module: $(COMMON_LIB_UNKNOWN))
endif
COMMON_LIB_MODULES := $(filter $(call common_lib_closure,$(COMMON_MODULES)),$(COMMON_LIB_ORDER))

COMMON_LIB_FLAGS = -std=c++11 -Wall -Wextra -MMD -MP -I$(COMMON_LIB_REPO) \
                   $(THREAD_FLAGS) $(COMMON_LIB_CXXFLAGS)

COMMON_LIB_TARGET := $(or $(strip $(shell $(CXX) -dumpmachine 2>/dev/null)),unknown)

# The key of a module: a POSIX cksum of everything that changes its objects.
# Single quotes in the text are quoted for the shell.
common_lib_sq = '
common_lib_key = $(shell printf '%s' '$(subst $(common_lib_sq),$(common_lib_sq)\$(common_lib_sq)$(common_lib_sq),$(CXX)|$(PLATFORM)|$(COMMON_LIB_FLAGS)|$(MODULE_SRCS_$(1)))' | cksum | tr ' ' -)

$(foreach m,$(COMMON_LIB_MODULES),$(eval COMMON_LIB_DIR_$(m) := $(COMMON_LIB_HERE)obj/$(COMMON_LIB_TARGET)/$(call common_lib_key,$(m))))
COMMON_LIBS = $(foreach m,$(COMMON_LIB_MODULES),$(COMMON_LIB_DIR_$(m))/libosxcross-tools-$(m).a)

# The compiler and the flags go through the environment, so that quotes in them
# do not matter.
define common_lib_rule
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_CXX := $$(CXX)
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_FLAGS := $$(COMMON_LIB_FLAGS)
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: FORCE
	@$$(MAKE) --no-print-directory -f $(COMMON_LIB_HERE)library-build.mk \
	  MODULE=$(1) LIB_DIR=$(COMMON_LIB_DIR_$(1)) V=$$(or $$(V),1)
endef
$(foreach m,$(COMMON_LIB_MODULES),$(eval $(call common_lib_rule,$(m))))

.PHONY: FORCE
FORCE:

.DEFAULT_GOAL := $(COMMON_LIB_GOAL)
