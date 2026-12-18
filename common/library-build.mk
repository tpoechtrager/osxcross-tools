# Builds one library of common/. Run by library.mk, which sets MODULE
# (common), LIB_DIR (the variant directory) and V, and passes the compiler and
# the flags in COMMON_LIB_CXX and COMMON_LIB_FLAGS.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))

include $(HERE)sources.mk

# The archiver that matches the compiler, unless AR is set (find-ar.sh).
ifeq ($(origin AR),default)
AR := $(shell $(HERE)find-ar.sh '$(firstword $(COMMON_LIB_CXX))')
endif

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

LIB = $(LIB_DIR)/libosxcross-tools-$(MODULE).a
OBJS = $(addprefix $(LIB_DIR)/o/,$(MODULE_SRCS_$(MODULE):.cpp=.o))

MAKEFLAGS += -r
.PHONY: all
all: $(LIB)
	@:

$(LIB_DIR)/o/%.o: $(HERE)%.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(COMMON_LIB_CXX) $(COMMON_LIB_FLAGS) -c -o $@ $<

# The archive is written again from all objects, so that an object that left
# the source list leaves the archive.
$(LIB): $(OBJS)
	$(call show,AR  $(notdir $@))
	$(Q)rm -f $@ && $(AR) rcs $@ $(OBJS)

-include $(OBJS:.o=.d)
