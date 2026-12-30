# The settings of OpenSSL and the command of its test (openssl-probe.sh).
# Included by crypto.mk, and before it by probe-start.mk, so that both run the
# same command. The variables that it needs are those of crypto.mk.

OPENSSL_FLAGS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(OPENSSL_FLAGS_DIR)/../once.mk

# The Windows build uses the builtin backend (see sources.mk for PLATFORM).
ENABLE_OPENSSL ?= $(if $(filter win32,$(PLATFORM)),0,auto)

ifeq ($(filter auto 1 0,$(ENABLE_OPENSSL)),)
$(error ENABLE_OPENSSL must be auto, 1 or 0)
endif

# "make clean" needs neither the flags nor the test.
CRYPTO_CLEAN_ONLY = $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

ifneq ($(ENABLE_OPENSSL),0)
ifeq ($(CRYPTO_CLEAN_ONLY),)
ifeq ($(origin OPENSSL_CFLAGS),undefined)
OPENSSL_CFLAGS := $(call pkg_config,pc_crypto_cflags,--cflags libcrypto)
endif
# OPENSSL_LIBS_DEFAULT is 1 if OPENSSL_LIBS does not come from the user.
ifeq ($(origin OPENSSL_LIBS),undefined)
OPENSSL_LIBS_DEFAULT := 1
OPENSSL_LIBS := $(or $(call pkg_config,pc_crypto_libs,--libs libcrypto),\
                     -lcrypto)
endif
endif
endif

# The defines of the objects that the test shares with the library.
OPENSSL_DEFINES = -DOSXCROSS_TOOLS_CRYPTO_OPENSSL=1 \
                  -DOSXCROSS_TOOLS_DEFAULT_CRYPTO='"openssl"'

PROBE_COMMAND_openssl =
ifeq ($(ENABLE_OPENSSL),auto)
ifeq ($(CRYPTO_CLEAN_ONLY),)
ifeq ($(OPENSSL_PROBE_DIR),)
# The objects of the test, for each compiler and set of flags of the objects.
OPENSSL_PROBE_ID := $(call once_cksum,openssl_probe,$(CXX)|$(CXX_ID)|$(PLATFORM)|$(filter-out -I$(CRYPTO_ROOT),$(COMMON_LIB_FLAGS))|$(OPENSSL_CFLAGS))
OPENSSL_PROBE_DIR := $(OPENSSL_PROBE_ROOT)/openssl-probe-$(OPENSSL_PROBE_ID)
endif

# What the result depends on. A make that runs this one, such as the one in the
# root, may have it already.
OPENSSL_PROBE_FOR := $(OPENSSL_PROBE_DIR)|$(COMMON_LIB_LINK_FLAGS)|$(OPENSSL_LIBS)
ifeq ($(OSXCROSS_TOOLS_OPENSSL_PROBE_FOR),$(OPENSSL_PROBE_FOR))
OPENSSL_PROBE := $(OSXCROSS_TOOLS_OPENSSL_PROBE)
endif

# The limit is for a compiler or a library that hangs, not for a slow machine.
OPENSSL_PROBE_SECONDS ?= 120

# The values go to the script in its environment.
PROBE_COMMAND_openssl := CS_ROOT=$(call shell_quote,$(CRYPTO_ROOT)) \
  CS_DIR=$(call shell_quote,$(OPENSSL_PROBE_DIR)) \
  CS_MAKE=$(call shell_quote,$(MAKE)) \
  CS_CXX=$(call shell_quote,$(CXX)) \
  CS_FLAGS=$(call shell_quote,$(COMMON_LIB_FLAGS) $(OPENSSL_DEFINES)) \
  CS_CFLAGS=$(call shell_quote,$(OPENSSL_CFLAGS)) \
  CS_LDFLAGS=$(call shell_quote,$(COMMON_LIB_LINK_FLAGS)) \
  CS_LIBS=$(call shell_quote,$(OPENSSL_LIBS) $(PLATFORM_LIBS)) \
  sh '$(OPENSSL_FLAGS_DIR)/openssl-probe-start.sh' $(OPENSSL_PROBE_SECONDS)
endif
endif
