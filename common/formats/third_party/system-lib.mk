# Decides for one library whether to use the one of the system or to build
# the pinned version (see README.md). Included by xz.mk, libdeflate.mk and
# bzip2.mk, which set these variables first:
#
#   SYSLIB_NAME      xz, libdeflate or bzip2 (the name of the directory)
#   SYSLIB_VAR       LZMA, LIBDEFLATE or BZIP2: SYSTEM_<SYSLIB_VAR> chooses
#   SYSLIB_PC        the name for pkg-config
#   SYSLIB_DEFAULT_LIBS  the linker flags if pkg-config does not know it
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
SYSLIB_MODE := $(SYSTEM_$(SYSLIB_VAR))
SYSLIB_USE :=

ifeq ($(filter auto 1 0,$(SYSLIB_MODE)),)
$(error SYSTEM_$(SYSLIB_VAR) must be auto, 1 or 0)
endif

# "make clean" needs neither the flags nor the test.
SYSLIB_CLEAN_ONLY := $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

ifeq ($(SYSLIB_CLEAN_ONLY),)
ifneq ($(SYSLIB_MODE),0)
ifeq ($(origin SYSTEM_$(SYSLIB_VAR)_CFLAGS),undefined)
SYSTEM_$(SYSLIB_VAR)_CFLAGS := $(shell pkg-config --cflags $(SYSLIB_PC) 2>/dev/null)
endif
ifeq ($(origin SYSTEM_$(SYSLIB_VAR)_LIBS),undefined)
SYSTEM_$(SYSLIB_VAR)_LIBS := $(or $(shell pkg-config --libs $(SYSLIB_PC) 2>/dev/null),$(SYSLIB_DEFAULT_LIBS))
endif

# The result is "1 <version>" or "0 <reason>". The values go to the script in
# its environment, in single quotes.
SYSLIB_PROBE := $(shell XG_LIB='$(SYSLIB_NAME)' XG_ROOT='$(SYSLIB_DIR)/..' \
                  XG_OBJ='$(THIRD_PARTY_PROBE_DIR)' XG_CXX='$(CXX)' \
                  XG_CXXFLAGS='$(or $(CXXFLAGS),-O2) $(THREAD_FLAGS)' \
                  XG_LDFLAGS='$(LDFLAGS)' \
                  XG_CFLAGS='$(SYSTEM_$(SYSLIB_VAR)_CFLAGS)' \
                  XG_LIBS='$(SYSTEM_$(SYSLIB_VAR)_LIBS)' \
                  sh '$(SYSLIB_DIR)/../../lock.sh' \
                  '$(THIRD_PARTY_PROBE_DIR)/$(SYSLIB_NAME)-probe.lock' \
                  sh '$(SYSLIB_DIR)/system-probe.sh')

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
