# The settings of one library of the system and the command of its test
# (system-probe.sh). Included by system-lib.mk, and before it by
# probe-start.mk, so that both run the same command. SYSLIB_VAR (LZMA,
# LIBDEFLATE, BZIP2 or LZFSE) names the library; the other variables are those
# of system-lib.mk.

SYSLIB_FLAGS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(SYSLIB_FLAGS_DIR)/../../once.mk

# The name (of the directory), the name for pkg-config, and the linker flags if
# pkg-config does not know it.
SYSLIB_LZMA = xz liblzma -llzma
SYSLIB_LIBDEFLATE = libdeflate libdeflate -ldeflate
SYSLIB_BZIP2 = bzip2 bzip2 -lbz2
SYSLIB_LZFSE = lzfse lzfse -llzfse
SYSLIB_NAME := $(word 1,$(SYSLIB_$(SYSLIB_VAR)))
SYSLIB_PC := $(word 2,$(SYSLIB_$(SYSLIB_VAR)))
SYSLIB_DEFAULT_LIBS := $(word 3,$(SYSLIB_$(SYSLIB_VAR)))

SYSTEM_$(SYSLIB_VAR) ?= $(if $(filter win32,$(PLATFORM)),0,auto)

# Checked here, so that a wrong value stops make before any test runs.
ifeq ($(filter auto 1 0,$(SYSTEM_$(SYSLIB_VAR))),)
$(error SYSTEM_$(SYSLIB_VAR) must be auto, 1 or 0)
endif

# "make clean" needs neither the flags nor the test.
SYSLIB_CLEAN_ONLY := $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

PROBE_COMMAND_$(SYSLIB_NAME) :=
ifeq ($(SYSLIB_CLEAN_ONLY),)
ifneq ($(filter auto 1,$(SYSTEM_$(SYSLIB_VAR))),)
ifeq ($(origin SYSTEM_$(SYSLIB_VAR)_CFLAGS),undefined)
SYSTEM_$(SYSLIB_VAR)_CFLAGS := $(call pkg_config,pc_$(SYSLIB_NAME)_cflags,--cflags $(SYSLIB_PC))
endif
ifeq ($(origin SYSTEM_$(SYSLIB_VAR)_LIBS),undefined)
SYSTEM_$(SYSLIB_VAR)_LIBS := $(or $(call pkg_config,pc_$(SYSLIB_NAME)_libs,--libs $(SYSLIB_PC)),$(SYSLIB_DEFAULT_LIBS))
endif

# The values go to the script in its environment.
PROBE_COMMAND_$(SYSLIB_NAME) := XG_LIB='$(SYSLIB_NAME)' \
  XG_ROOT=$(call shell_quote,$(SYSLIB_FLAGS_DIR)/..) \
  XG_OBJ=$(call shell_quote,$(THIRD_PARTY_PROBE_DIR)) \
  XG_CXX=$(call shell_quote,$(CXX)) \
  XG_CXXFLAGS=$(call shell_quote,$(or $(CXXFLAGS),-O2) $(THREAD_FLAGS)) \
  XG_LDFLAGS=$(call shell_quote,$(LDFLAGS)) \
  XG_CFLAGS=$(call shell_quote,$(SYSTEM_$(SYSLIB_VAR)_CFLAGS)) \
  XG_LIBS=$(call shell_quote,$(SYSTEM_$(SYSLIB_VAR)_LIBS)) \
  sh '$(SYSLIB_FLAGS_DIR)/../../lock.sh' \
  '$(THIRD_PARTY_PROBE_DIR)/$(SYSLIB_NAME)-probe.lock' \
  sh '$(SYSLIB_FLAGS_DIR)/system-probe.sh'
endif
endif
