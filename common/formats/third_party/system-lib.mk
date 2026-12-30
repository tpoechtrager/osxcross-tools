# Decides for one library whether to use the one of the system or to build
# the pinned version (see README.md). Included by xz.mk, libdeflate.mk,
# bzip2.mk and lzfse.mk, which set these variables first:
#
#   SYSLIB_VAR       LZMA, LIBDEFLATE, BZIP2 or LZFSE: SYSTEM_<SYSLIB_VAR>
#                    chooses
#   SYSLIB_PINNED    the version that is built otherwise
#
# SYSTEM_<SYSLIB_VAR> is auto (default: use the system library if the test
# of system-probe.sh passes, else build ours), 1 (use the system library,
# stop if the test fails) or 0 (build ours). SYSTEM_<SYSLIB_VAR>_CFLAGS and
# SYSTEM_<SYSLIB_VAR>_LIBS are the flags for the library (default: from
# pkg-config).
#
# It sets SYSLIB_USE to 1 if the system library is used, and prints one line
# that says which library it is and why. The including Makefile has set
# THIRD_PARTY_PROBE_DIR (where the result of the test is kept), CXX,
# CXXFLAGS (may be empty), LDFLAGS and THREAD_FLAGS.

# SYSLIB_QUIET=1 leaves out the line (the make of the library in library.mk
# has printed it already).
SYSLIB_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(SYSLIB_DIR)/system-flags.mk
SYSLIB_MODE := $(SYSTEM_$(SYSLIB_VAR))
SYSLIB_USE :=

ifeq ($(SYSLIB_CLEAN_ONLY),)
ifneq ($(SYSLIB_MODE),0)
# The result is "1 <version>" or "0 <reason>" (system-flags.mk).
SYSLIB_PROBE := $(call once,syslib_$(SYSLIB_NAME),$(PATH)$(call once_given,PATH)|$(PROBE_COMMAND_$(SYSLIB_NAME)),$(PROBE_COMMAND_$(SYSLIB_NAME)))

ifeq ($(firstword $(SYSLIB_PROBE)),1)
SYSLIB_USE := 1
ifndef SYSLIB_QUIET
$(info $(SYSLIB_NAME): using the system library, $(wordlist 2,99,$(SYSLIB_PROBE)) (SYSTEM_$(SYSLIB_VAR)=$(SYSLIB_MODE)))
endif
else ifeq ($(SYSLIB_MODE),1)
$(error $(SYSLIB_NAME): the system library cannot be used (SYSTEM_$(SYSLIB_VAR)=1): $(wordlist 2,99,$(SYSLIB_PROBE)))
else
ifndef SYSLIB_QUIET
$(info $(SYSLIB_NAME): building $(SYSLIB_PINNED) from source, the system library cannot be used: $(wordlist 2,99,$(SYSLIB_PROBE)))
endif
endif
else
ifndef SYSLIB_QUIET
$(info $(SYSLIB_NAME): building $(SYSLIB_PINNED) from source (SYSTEM_$(SYSLIB_VAR)=0))
endif
endif
endif
