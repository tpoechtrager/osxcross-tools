# The crypto backends of the crypto module (see crypto.h). Included by
# library.mk, which needs the flags, the libraries and the key of the library,
# and by library-build.mk, which compiles the sources.
#
#   ENABLE_OPENSSL=auto|1|0
#                       use OpenSSL 3.0 or later, or LibreSSL (default:
#                       auto). auto builds and runs a test program with the
#                       OpenSSL backend (openssl-probe.sh) in every build and
#                       uses OpenSSL only if that works; otherwise it falls
#                       back to the builtin backend and the build goes on.
#                       1 uses OpenSSL without the test, so that errors show.
#                       0 uses the builtin backend only.
#   OPENSSL_CFLAGS, OPENSSL_LIBS
#                       the flags for OpenSSL (default: from pkg-config,
#                       else -lcrypto)
#   BUILTIN=auto|0      compile in the builtin backend (default: auto, if
#                       builtin/ has sources). The SHA code of builtin/sha.*
#                       is always compiled in.
#   OPENSSL_PROBE_SECONDS=<num>
#                       how long the test may take (default: 120); after that,
#                       OpenSSL is not used
#   CRYPTO=openssl|builtin
#                       the default backend (default: openssl if OpenSSL is
#                       used, else builtin). A backend that is not compiled
#                       in is an error.
#
# Both backends can be compiled in; OSXCROSS_TOOLS_CRYPTO then selects one at
# run time (see crypto.h). The test in auto mode keeps its objects, and the
# library takes openssl.o from it.
#
# The including Makefile sets:
#
#   CRYPTO_ROOT         the root of the repository
#   OPENSSL_PROBE_ROOT  where the directory of the test goes
#   COMMON_LIB_FLAGS    the flags of the objects of the library
#   COMMON_LIB_LINK_FLAGS
#                       the flags for linking a program, before the objects
#   CXX, CXX_ID, PLATFORM, PLATFORM_LIBS
#   CRYPTO_MD5_ONLY=1   if it uses only MD5, so that CRYPTO=openssl for the
#                       other tools is not an error without OpenSSL
#
# It sets:
#
#   MODULE_SRCS_crypto  the sources of the module, relative to common/
#   CRYPTO_FLAGS        the defines for the sources of the module. The flags
#                       of OpenSSL are not among them: only openssl.cpp gets
#                       them, see library-build.mk.
#   OPENSSL_USED        1 if OpenSSL is used
#   OPENSSL_PROBE_DIR   where openssl.o is, in auto mode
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

include $(CRYPTO_DIR)/openssl-flags.mk
# CRYPTO_APPLE_CERTS=0 leaves out Apple's built-in certificates, which
# identity/lookup.h uses (tools/shasum.mk).
CRYPTO_APPLE_CERTS ?= 1
ifeq ($(CRYPTO_APPLE_CERTS),1)
include $(CRYPTO_DIR)/../formats/third_party/apple-roots/apple-roots.mk
endif

# OPENSSL_USED is 1 or empty. CRYPTO_MESSAGE is what make prints.
OPENSSL_USED =
CRYPTO_MESSAGE = builtin (ENABLE_OPENSSL=0)

ifeq ($(ENABLE_OPENSSL),1)
OPENSSL_USED = 1
CRYPTO_MESSAGE = openssl (ENABLE_OPENSSL=1)
endif

ifeq ($(ENABLE_OPENSSL),auto)
ifeq ($(CRYPTO_CLEAN_ONLY),)
# The result is "1 <version>" or "0 <reason>" (openssl-flags.mk). A make that
# runs this one or probe-start.mk may have it already.
ifeq ($(OPENSSL_PROBE),)
OPENSSL_PROBE := $(shell $(PROBE_COMMAND_openssl))
endif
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
  crypto/auth/jwt.cpp \
  crypto/auth/s3-signature.cpp \
  crypto/builtin/sha.cpp \
  crypto/cms/cms.cpp \
  crypto/cms/timestamp-client.cpp \
  crypto/crypto.cpp \
  crypto/der/der.cpp \
  crypto/identity/installer.cpp \
  crypto/identity/lookup.cpp \
  crypto/identity/purpose.cpp \
  crypto/kdf.cpp \
  crypto/keychain/reader.cpp \
  crypto/md5.cpp \
  crypto/trust/chain.cpp \
  crypto/x509/pkcs12.cpp \
  crypto/x509/x509.cpp
CRYPTO_FLAGS =
CRYPTO_LIBS =

ifeq ($(CRYPTO_APPLE_CERTS),1)
MODULE_SRCS_crypto += crypto/identity/apple-certificates.cpp
CRYPTO_FLAGS += $(APPLE_ROOTS_CPPFLAGS)
endif

ifneq ($(OPENSSL_USED),)
MODULE_SRCS_crypto += crypto/openssl/openssl.cpp
CRYPTO_FLAGS += -DOSXCROSS_TOOLS_CRYPTO_OPENSSL=1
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

ifeq ($(CRYPTO_CLEAN_ONLY),)
CRYPTO_BACKENDS := $(if $(OPENSSL_USED),openssl) \
  $(if $(BUILTIN_CRYPTO_SRCS),builtin) $(if $(CRYPTO_MD5_ONLY),openssl)
ifneq ($(filter-out $(CRYPTO_BACKENDS),$(CRYPTO)),)
$(error CRYPTO=$(CRYPTO): not a backend that is compiled in \
  (openssl needs OpenSSL, builtin needs BUILTIN other than 0))
endif
endif

CRYPTO_FLAGS += -DOSXCROSS_TOOLS_DEFAULT_CRYPTO='"$(CRYPTO)"'

# The choice of the backends and the flags of openssl.o. The objects do not
# depend on the libraries.
CRYPTO_CONFIG = $(OPENSSL_USED)|$(CRYPTO)|$(if $(OPENSSL_USED),$(ENABLE_OPENSSL)|$(OPENSSL_CFLAGS))
