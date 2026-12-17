# Shared by Makefile and tests/Makefile, which set ROOT to the root of the
# repository and OBJ to their object directory before they include it: the
# sources of codesign and the crypto backends.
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
#                       src/crypto/builtin/ has sources)
#   CRYPTO=openssl|builtin
#                       the default backend (default: openssl if OpenSSL is
#                       used, else builtin)
#
# Both backends can be compiled in; OSXCROSS_CODESIGN_CRYPTO then selects
# one at run time (see src/crypto/crypto.h). The result of the test in auto
# mode is kept in $(OBJ)/openssl-probe/ and used again until the compiler,
# the flags or the version of libcrypto change.

# The sources of codesign without main.cpp and the crypto backends,
# relative to src/.
LIB_SRCS = \
  util/regex.cpp \
  http/http.cpp \
  der/der.cpp \
  dmg/dmg.cpp \
  signature/blob.cpp \
  signature/code-directory.cpp \
  signature/constraints.cpp \
  signature/entitlements.cpp \
  signature/detached.cpp \
  signature/embedded.cpp \
  requirements/requirements.cpp \
  x509/x509.cpp \
  x509/pkcs12.cpp \
  cms/cms.cpp \
  identity/identity.cpp \
  identity/keychain.cpp \
  sign/identifier.cpp \
  sign/common.cpp \
  sign/macho.cpp \
  sign/dmg.cpp \
  sign/detached.cpp \
  verify/signature.cpp \
  verify/macho.cpp \
  verify/dmg.cpp \
  display/display.cpp \
  verify/requirement.cpp \
  bundle/bundle.cpp \
  bundle/resources.cpp \
  bundle/detached.cpp \
  bundle/changes.cpp \
  bundle/code.cpp \
  program/options.cpp \
  program/codesign.cpp \
  macho/macho.cpp \
  macho/file.cpp \
  macho/image.cpp \
  macho/edit.cpp

BUILTIN ?= auto

ifeq ($(BUILTIN),0)
BUILTIN_CRYPTO_SRCS =
else
BUILTIN_CRYPTO_SRCS := $(patsubst $(ROOT)/src/%,%,\
                         $(wildcard $(ROOT)/src/crypto/builtin/*.cpp))
endif

# The Windows build uses the builtin backend (see ../common/sources.mk for
# PLATFORM, which the Makefile sets before it includes this file).
ENABLE_OPENSSL ?= $(if $(filter win32,$(PLATFORM)),0,auto)

ifeq ($(filter auto 1 0,$(ENABLE_OPENSSL)),)
$(error ENABLE_OPENSSL must be auto, 1 or 0)
endif

# "make clean" needs neither the flags nor the test.
CLEAN_ONLY = $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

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
CRYPTO_MESSAGE = builtin (ENABLE_OPENSSL=0)

ifeq ($(ENABLE_OPENSSL),1)
OPENSSL_USED = 1
CRYPTO_MESSAGE = openssl (ENABLE_OPENSSL=1)
endif

ifeq ($(ENABLE_OPENSSL),auto)
ifeq ($(CLEAN_ONLY),)
# The result is "1 <version>" or "0 <reason>". The values go to the script in
# its environment, in single quotes.
OPENSSL_PROBE := $(shell CS_ROOT='$(ROOT)' CS_OBJ='$(OBJ)' CS_CXX='$(CXX)' \
                   CS_CXXFLAGS='$(CXXFLAGS)' CS_LDFLAGS='$(LDFLAGS)' \
                   CS_CFLAGS='$(OPENSSL_CFLAGS)' CS_LIBS='$(OPENSSL_LIBS)' \
                   sh '$(ROOT)/openssl-probe.sh')
ifeq ($(firstword $(OPENSSL_PROBE)),1)
OPENSSL_USED = 1
CRYPTO_MESSAGE = openssl ($(wordlist 2,99,$(OPENSSL_PROBE)))
else
CRYPTO_MESSAGE = builtin ($(wordlist 2,99,$(OPENSSL_PROBE)))
endif
endif
endif

ifeq ($(CLEAN_ONLY),)
$(info crypto: $(CRYPTO_MESSAGE))
endif

CRYPTO_SRCS = crypto/crypto.cpp crypto/kdf.cpp
CRYPTO_FLAGS =
CRYPTO_LIBS =

ifneq ($(OPENSSL_USED),)
CRYPTO_SRCS += crypto/openssl/openssl.cpp
CRYPTO_FLAGS += -DCODESIGN_CRYPTO_OPENSSL=1 $(OPENSSL_CFLAGS)
CRYPTO_LIBS += $(OPENSSL_LIBS)
CRYPTO ?= openssl
else
CRYPTO ?= builtin
endif

ifneq ($(BUILTIN_CRYPTO_SRCS),)
CRYPTO_SRCS += $(BUILTIN_CRYPTO_SRCS)
CRYPTO_FLAGS += -DCODESIGN_CRYPTO_BUILTIN=1
endif

ifeq ($(OPENSSL_USED)$(BUILTIN_CRYPTO_SRCS),)
ifeq ($(CLEAN_ONLY),)
$(error no crypto backend: OpenSSL is not used and BUILTIN=0)
endif
endif

CRYPTO_FLAGS += -DCODESIGN_DEFAULT_CRYPTO='"$(CRYPTO)"'

ALL_LIB_SRCS = $(CRYPTO_SRCS) $(LIB_SRCS)
