# Values that a program has to find out, such as the target of the compiler or
# the flags of pkg-config. The make in the root hands them on to the makes of
# the tools, so that each one is found out once in a build.
#
#   $(call once,<name>,<input>,<command>)
#
# returns the output of the shell command. If the calling make handed on the
# output for the same name and input (once_export), the command does not run.
# The input must name everything that the output depends on and that a make
# below the root can change, such as the compiler or its flags. Nothing is kept
# for the next build.
#
#   $(call once_export,<targets>)
#
# hands the values found so far to the recipes of the targets.
ifndef ONCE_MK
ONCE_MK = 1

# "make clean" alone asks neither the compiler nor the system.
CLEAN_ONLY := $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

ONCE_NAMES :=

# Not empty if both texts are the same.
once_same = $(and $(findstring x$(1)x,x$(2)x),$(findstring x$(2)x,x$(1)x))

# value: a $ in a value from the environment is not a reference of make.
once = $(eval ONCE_IN_$(1) := $$(2))$(eval ONCE_OUT_$(1) := $$(if $$(call once_same,$$(value OSXCROSS_TOOLS_IN_$(1)),$$(2)),$$(value OSXCROSS_TOOLS_OUT_$(1)),$$(shell $$(3))))$(eval ONCE_NAMES += $(1))$(ONCE_OUT_$(1))

define once_export_one
$(2): export OSXCROSS_TOOLS_IN_$(1) := $$(ONCE_IN_$(1))
$(2): export OSXCROSS_TOOLS_OUT_$(1) := $$(ONCE_OUT_$(1))
endef
once_export = $(foreach n,$(sort $(ONCE_NAMES)),$(eval $(call once_export_one,$(n),$(1))))

# The directory of this make if one of the paths is relative: it names another
# file in the directory of a tool, so the value is not used there.
once_relative = $(if $(filter-out /%,$(foreach p,$(1),$(if $(findstring /,$(p)),$(p)))),$(CURDIR))

# The same if one of the variables is set on the command line: before GNU make
# 4.4, $(shell) does not get it, but the makes below do.
once_given = $(if $(filter command,$(foreach v,$(1),$(origin $(v)))),$(CURDIR))

# $(call once_cksum,<name>,<text>): shell_cksum (sources.mk) of the text.
once_cksum = $(call once,sum_$(1),$(2),printf '%s' $(call shell_quote,$(2)) | cksum | tr ' ' -)

# $(call pkg_config,<name>,<arguments>): the output of pkg-config.
PKG_CONFIG_VARS = PATH PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
pkg_config = $(call once,$(1),$(foreach v,$(PKG_CONFIG_VARS),$($(v))|)$(2)|$(call once_given,$(PKG_CONFIG_VARS))$(call once_relative,$(subst :, ,$(PKG_CONFIG_PATH) $(PKG_CONFIG_LIBDIR))),pkg-config $(2) 2>/dev/null)

endif
