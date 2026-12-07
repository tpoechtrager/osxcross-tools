# Shared by Makefile and tests/Makefile, which set ROOT to the root of the
# repository before they include it: the sources of codesign and the crypto
# backends.
#
#   OPENSSL=auto|1|0    use OpenSSL 3.0 or later (default: auto, if
#                       pkg-config finds it or a test program links)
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
# one at run time (see src/crypto/crypto.h).

# The sources of codesign without main.cpp and the crypto backends,
# relative to src/.
LIB_SRCS = \
  util/bytes.cpp \
  util/text.cpp \
  util/file.cpp \
  util/terminal.cpp \
  http/http.cpp \
  plist/plist.cpp \
  der/der.cpp \
  dmg/dmg.cpp \
  signature/blob.cpp \
  signature/code-directory.cpp \
  signature/entitlements.cpp \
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

OPENSSL ?= auto

ifeq ($(OPENSSL),auto)
ifneq ($(shell pkg-config --atleast-version=3.0 libcrypto 2>/dev/null && \
               echo 1),)
OPENSSL := 1
else
OPENSSL_PROBE = '\#include <openssl/opensslv.h>\n\#if OPENSSL_VERSION_MAJOR < 3\n\#error\n\#endif\nint main() { return 0; }\n'
OPENSSL := $(shell printf $(OPENSSL_PROBE) | \
             $(CXX) $(OPENSSL_CFLAGS) -x c++ -o /dev/null - \
             $(or $(OPENSSL_LIBS),-lcrypto) 2>/dev/null && echo 1 || echo 0)
endif
endif

CRYPTO_SRCS = crypto/crypto.cpp crypto/kdf.cpp
CRYPTO_FLAGS =
CRYPTO_LIBS =

ifeq ($(OPENSSL),1)
OPENSSL_CFLAGS ?= $(shell pkg-config --cflags libcrypto 2>/dev/null)
OPENSSL_LIBS ?= $(or $(shell pkg-config --libs libcrypto 2>/dev/null),\
                     -lcrypto)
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

CRYPTO_FLAGS += -DCODESIGN_DEFAULT_CRYPTO='"$(CRYPTO)"'

ALL_LIB_SRCS = $(CRYPTO_SRCS) $(LIB_SRCS)
