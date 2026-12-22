# The settings of OpenSSL and the command of its test (openssl-probe.sh).
# Included by crypto.mk, and before it by probe-start.mk, so that both run the
# same command. The variables that it needs are those of crypto.mk.

OPENSSL_FLAGS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

# The Windows build uses the builtin backend (see sources.mk for PLATFORM).
ENABLE_OPENSSL ?= $(if $(filter win32,$(PLATFORM)),0,auto)

ifeq ($(filter auto 1 0,$(ENABLE_OPENSSL)),)
$(error ENABLE_OPENSSL must be auto, 1 or 0)
endif

# "make clean" needs neither the flags nor the test.
CRYPTO_CLEAN_ONLY = $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

ifneq ($(ENABLE_OPENSSL),0)
ifeq ($(origin OPENSSL_CFLAGS),undefined)
OPENSSL_CFLAGS := $(shell pkg-config --cflags libcrypto 2>/dev/null)
endif
ifeq ($(origin OPENSSL_LIBS),undefined)
OPENSSL_LIBS := $(or $(shell pkg-config --libs libcrypto 2>/dev/null),\
                     -lcrypto)
endif
endif

PROBE_COMMAND_openssl =
ifeq ($(ENABLE_OPENSSL),auto)
ifeq ($(CRYPTO_CLEAN_ONLY),)
# The values go to the script in its environment.
PROBE_COMMAND_openssl := CS_ROOT=$(call shell_quote,$(CRYPTO_ROOT)) \
  CS_OBJ=$(call shell_quote,$(CRYPTO_PROBE_DIR)) \
  CS_CXX=$(call shell_quote,$(CXX)) \
  CS_CXXFLAGS=$(call shell_quote,$(CXXFLAGS)) \
  CS_LDFLAGS=$(call shell_quote,$(LDFLAGS)) \
  CS_CFLAGS=$(call shell_quote,$(OPENSSL_CFLAGS)) \
  CS_LIBS=$(call shell_quote,$(OPENSSL_LIBS)) \
  sh '$(OPENSSL_FLAGS_DIR)/../lock.sh' \
  '$(CRYPTO_PROBE_DIR)/openssl-probe.lock' \
  sh '$(OPENSSL_FLAGS_DIR)/openssl-probe.sh'
endif
endif
