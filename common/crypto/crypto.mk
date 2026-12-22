# The crypto backends of the crypto module (see crypto.h). Included by
# library.mk, which needs the flags, the libraries and the key of the library,
# and by library-build.mk, which compiles the sources.
#
#   ENABLE_OPENSSL=auto|1|0
#                       use OpenSSL 3.0 or later, or LibreSSL (default:
#                       auto). auto builds and runs a test program with the
#                       OpenSSL backend (openssl-probe.sh) and uses OpenSSL
#                       only if that works; otherwise it falls back to the
#                       builtin backend and the build goes on. 1 uses OpenSSL
#                       without the test, so that errors show. 0 uses the
#                       builtin backend only.
#   OPENSSL_CFLAGS, OPENSSL_LIBS
#                       the flags for OpenSSL (default: from pkg-config,
#                       else -lcrypto)
#   BUILTIN=auto|0      compile in the builtin backend (default: auto, if
#                       builtin/ has sources). The SHA code of builtin/sha.*
#                       is always compiled in.
#   CRYPTO=openssl|builtin
#                       the default backend (default: openssl if OpenSSL is
#                       used, else builtin)
#
# Both backends can be compiled in; OSXCROSS_TOOLS_CRYPTO then selects one at
# run time (see crypto.h). The result of the test in auto mode is kept in
# $(CRYPTO_PROBE_DIR)/openssl-probe/ and used again until the compiler, the
# flags or the version of libcrypto change.
#
# The including Makefile sets:
#
#   CRYPTO_ROOT         the root of the repository
#   CRYPTO_PROBE_DIR    where the result of the test is kept
#   CXX, CXXFLAGS (may be empty), LDFLAGS, PLATFORM
#
# It sets:
#
#   MODULE_SRCS_crypto  the sources of the module, relative to common/
#   CRYPTO_FLAGS        the flags for the sources of the module, and for code
#                       that has an #ifdef for a backend (the tests)
#   CRYPTO_LIBS         the libraries to link (OpenSSL)
#   CRYPTO_CONFIG       text that changes with the choice of the backends,
#                       for the key of the library
#
# CRYPTO_QUIET=1 leaves out the line that says which backend is used.

CRYPTO_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

BUILTIN ?= auto

# builtin/sha.cpp is the SHA code that the formats use too; it does not depend
# on BUILTIN.
ifeq ($(BUILTIN),0)
BUILTIN_CRYPTO_SRCS =
else
BUILTIN_CRYPTO_SRCS := $(patsubst $(CRYPTO_DIR)/%,crypto/%,\
                         $(filter-out $(CRYPTO_DIR)/builtin/sha.cpp,\
                           $(wildcard $(CRYPTO_DIR)/builtin/*.cpp)))
endif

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

# OPENSSL_USED is 1 or empty. CRYPTO_MESSAGE is what make prints.
OPENSSL_USED =
OPENSSL_PROBE =
CRYPTO_MESSAGE = builtin (ENABLE_OPENSSL=0)

ifeq ($(ENABLE_OPENSSL),1)
OPENSSL_USED = 1
CRYPTO_MESSAGE = openssl (ENABLE_OPENSSL=1)
endif

ifeq ($(ENABLE_OPENSSL),auto)
ifeq ($(CRYPTO_CLEAN_ONLY),)
# The result is "1 <version>" or "0 <reason>". The values go to the script in
# its environment, in single quotes.
OPENSSL_PROBE := $(shell CS_ROOT='$(CRYPTO_ROOT)' CS_OBJ='$(CRYPTO_PROBE_DIR)' \
                   CS_CXX='$(CXX)' CS_CXXFLAGS='$(CXXFLAGS)' \
                   CS_LDFLAGS='$(LDFLAGS)' CS_CFLAGS='$(OPENSSL_CFLAGS)' \
                   CS_LIBS='$(OPENSSL_LIBS)' \
                   sh '$(CRYPTO_DIR)/../lock.sh' \
                   '$(CRYPTO_PROBE_DIR)/openssl-probe.lock' \
                   sh '$(CRYPTO_DIR)/openssl-probe.sh')
ifeq ($(firstword $(OPENSSL_PROBE)),1)
OPENSSL_USED = 1
CRYPTO_MESSAGE = openssl ($(wordlist 2,99,$(OPENSSL_PROBE)))
else
CRYPTO_MESSAGE = builtin ($(wordlist 2,99,$(OPENSSL_PROBE)))
endif
endif
endif

ifeq ($(CRYPTO_CLEAN_ONLY),)
ifndef CRYPTO_QUIET
$(info crypto: $(CRYPTO_MESSAGE))
endif
endif

MODULE_SRCS_crypto = \
  crypto/builtin/sha.cpp \
  crypto/cms/cms.cpp \
  crypto/cms/timestamp-client.cpp \
  crypto/crypto.cpp \
  crypto/der/der.cpp \
  crypto/identity/lookup.cpp \
  crypto/kdf.cpp \
  crypto/keychain/reader.cpp \
  crypto/md5.cpp \
  crypto/trust/chain.cpp \
  crypto/x509/pkcs12.cpp \
  crypto/x509/x509.cpp
CRYPTO_FLAGS =
CRYPTO_LIBS =

ifneq ($(OPENSSL_USED),)
MODULE_SRCS_crypto += crypto/openssl/openssl.cpp
CRYPTO_FLAGS += -DOSXCROSS_TOOLS_CRYPTO_OPENSSL=1 $(OPENSSL_CFLAGS)
CRYPTO_LIBS += $(OPENSSL_LIBS)
CRYPTO ?= openssl
else
CRYPTO ?= builtin
endif

ifneq ($(BUILTIN_CRYPTO_SRCS),)
MODULE_SRCS_crypto += $(BUILTIN_CRYPTO_SRCS)
CRYPTO_FLAGS += -DOSXCROSS_TOOLS_CRYPTO_BUILTIN=1
endif

ifeq ($(OPENSSL_USED)$(BUILTIN_CRYPTO_SRCS),)
ifeq ($(CRYPTO_CLEAN_ONLY),)
$(error no crypto backend: OpenSSL is not used and BUILTIN=0)
endif
endif

CRYPTO_FLAGS += -DOSXCROSS_TOOLS_DEFAULT_CRYPTO='"$(CRYPTO)"'

# The choice of the backends and the library that the test found.
CRYPTO_CONFIG = $(OPENSSL_USED)|$(CRYPTO)|$(OPENSSL_PROBE)|$(OPENSSL_LIBS)
