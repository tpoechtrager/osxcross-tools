# The TLS backends of the tls module (see tls.h). Included by library.mk after
# crypto.mk, which has the variables of OpenSSL. library-build.mk copies the
# objects of the backends from the test.
#
#   ENABLE_OPENSSL, OPENSSL_CFLAGS, OPENSSL_LIBS, OPENSSL_PROBE_SECONDS
#                       as for the crypto library. TLS is tested on its own: it
#                       may be used although the crypto library cannot use
#                       OpenSSL, and the other way round.
#   ENABLE_MBEDTLS=auto|1|0
#                       use Mbed TLS (default: auto). auto uses it if OpenSSL
#                       is not used; without a usable library, the build goes
#                       on without TLS. 1 requires it, also next to OpenSSL,
#                       which stays the default then. 0 never uses it.
#   SYSTEM_MBEDTLS=auto|1|0
#                       the installed Mbed TLS (3.6 or 4) if it works, else our
#                       own build (default: auto; 0 for Windows), only the
#                       installed one, or always our own build
#   SYSTEM_MBEDTLS_CFLAGS, SYSTEM_MBEDTLS_LIBS
#                       the flags for the installed one (default: from
#                       pkg-config, else -lmbedtls -lmbedx509 -lmbedcrypto)
#   MBEDTLS_SOURCE=<tarball or directory>
#                       use this instead of downloading the release (tarball:
#                       its SHA-256 is checked; directory: used as it is)
#   MBEDTLS_DOWNLOAD=<dir>
#                       where the release is kept (default:
#                       formats/third_party/mbedtls/download)
#   MBEDTLS_CFLAGS      flags for the C files of our own build (default: -O2)
#   MBEDTLS_DOWNLOAD_SECONDS, MBEDTLS_BUILD_SECONDS
#                       how long the download may take (default: 120), and the
#                       download, the build and the test (default: 1200)
#
# The including Makefile sets what crypto.mk lists, and TLS_OBJ and TLS_TARGET.
#
# It sets:
#
#   MODULE_SRCS_tls     the sources of the module, relative to common/
#   TLS_FLAGS           the defines for them
#   TLS_LIBS            the libraries to link
#   TLS_CONFIG          text that changes with the choice, for the key of the
#                       library
#   TLS_PROBE_DIR       where the objects of the backends are
#   TLS_USED            openssl, system and own, as in tls-check.sh
#   TLS_NOTICE          a command that prints a notice at the end of a build
#                       without TLS, or empty

TLS_MK_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

ENABLE_MBEDTLS ?= auto
SYSTEM_MBEDTLS ?= $(if $(filter win32,$(PLATFORM)),0,auto)

ifeq ($(filter auto 1 0,$(ENABLE_MBEDTLS)),)
$(error ENABLE_MBEDTLS must be auto, 1 or 0)
endif
ifeq ($(filter auto 1 0,$(SYSTEM_MBEDTLS)),)
$(error SYSTEM_MBEDTLS must be auto, 1 or 0)
endif

MBEDTLS_CFLAGS ?= -O2
MBEDTLS_DOWNLOAD ?= $(TLS_MK_DIR)/../formats/third_party/mbedtls/download
MBEDTLS_DOWNLOAD_SECONDS ?= 120
MBEDTLS_BUILD_SECONDS ?= 1200
ifeq ($(origin CC),default)
CC := $(patsubst %c++,%cc,$(patsubst %g++,%gcc,$(patsubst %clang++,%clang,$(CXX))))
endif

MODULE_SRCS_tls = tls/tls.cpp tls/transport.cpp tls/trust.cpp
TLS_FLAGS =
TLS_LIBS =
TLS_USED =
TLS_NOTICE =

ifeq ($(CRYPTO_CLEAN_ONLY),)
# tls_openssl_lib <name>,<flags>: those of the flags that name libcrypto or
# libssl, not a directory such as -L/opt/libressl.
tls_openssl_lib = $(filter -l$(1)% -l:lib$(1).% lib$(1).%,$(notdir $(filter-out -L%,$(2))))
# libssl belongs to the libcrypto in OPENSSL_LIBS: the library next to it.
tls_ssl_name = $(patsubst ./%,%,$(dir $(1)))$(subst crypto,ssl,$(notdir $(1)))
ifneq ($(ENABLE_OPENSSL),0)
ifeq ($(OPENSSL_LIBS_DEFAULT),)
TLS_OPENSSL_LIBS := $(if $(call tls_openssl_lib,ssl,$(OPENSSL_LIBS)),$(OPENSSL_LIBS),$(foreach f,$(OPENSSL_LIBS),$(if $(call tls_openssl_lib,crypto,$(f)),$(call tls_ssl_name,$(f))) $(f)))
else
TLS_OPENSSL_LIBS := $(or $(call pkg_config,pc_openssl_libs,--libs openssl),-lssl -lcrypto)
endif
endif

# The pkg-config files have the same names in 3.6 and in 4.
ifeq ($(filter 0,$(ENABLE_MBEDTLS) $(SYSTEM_MBEDTLS)),)
ifeq ($(origin SYSTEM_MBEDTLS_CFLAGS),undefined)
SYSTEM_MBEDTLS_CFLAGS := $(call pkg_config,pc_mbedtls_cflags,--cflags mbedtls mbedx509 mbedcrypto)
endif
ifeq ($(origin SYSTEM_MBEDTLS_LIBS),undefined)
SYSTEM_MBEDTLS_LIBS := $(or $(call pkg_config,pc_mbedtls_libs,--libs mbedtls mbedx509 mbedcrypto),-lmbedtls -lmbedx509 -lmbedcrypto)
endif
endif

TLS_CRYPTO_OBJS := $(if $(filter auto1,$(ENABLE_OPENSSL)$(OPENSSL_USED)),$(addprefix $(OPENSSL_PROBE_DIR)/crypto/,crypto.o openssl/openssl.o))
# One directory for each set of flags: a build that runs at the same time with
# others must not change the files that this one takes from there. The key does
# not depend on the place of the repository, as common_lib_key.
TLS_PROBE_DIR := $(TLS_OBJ)/$(TLS_TARGET)/tls-probe-$(call once_cksum,tls_probe,$(CXX)|$(CXX_ID)|$(PLATFORM)|$(filter-out -I$(CRYPTO_ROOT),$(COMMON_LIB_FLAGS))|$(COMMON_LIB_LINK_FLAGS)|$(OPENSSL_CFLAGS)|$(TLS_OPENSSL_LIBS)|$(if $(TLS_CRYPTO_OBJS),$(notdir $(OPENSSL_PROBE_DIR)))|$(SYSTEM_MBEDTLS_CFLAGS)|$(SYSTEM_MBEDTLS_LIBS)|$(CC)|$(MBEDTLS_CFLAGS)|$(MBEDTLS_SOURCE))

# As for OSXCROSS_TOOLS_OPENSSL_PROBE.
TLS_PROBE_FOR := $(TLS_PROBE_DIR)|$(ENABLE_OPENSSL)|$(ENABLE_MBEDTLS)|$(SYSTEM_MBEDTLS)
ifeq ($(OSXCROSS_TOOLS_TLS_PROBE_FOR),$(TLS_PROBE_FOR))
TLS_PROBE := $(OSXCROSS_TOOLS_TLS_PROBE)
else
TLS_PROBE := $(shell TLS_ROOT=$(call shell_quote,$(CRYPTO_ROOT)) \
  TLS_OBJ=$(call shell_quote,$(TLS_OBJ)) \
  TLS_TARGET=$(call shell_quote,$(TLS_TARGET)) \
  TLS_DIR=$(call shell_quote,$(TLS_PROBE_DIR)) \
  TLS_MAKE=$(call shell_quote,$(MAKE)) \
  TLS_CXX=$(call shell_quote,$(CXX)) \
  TLS_CXX_ID=$(call shell_quote,$(CXX_ID)) \
  TLS_AR=$(call shell_quote,$(if $(filter default,$(origin AR)),,$(AR))) \
  TLS_FLAGS=$(call shell_quote,$(COMMON_LIB_FLAGS)) \
  TLS_LDFLAGS=$(call shell_quote,$(COMMON_LIB_LINK_FLAGS)) \
  TLS_PLATFORM=$(PLATFORM) \
  TLS_PLATFORM_LIBS=$(call shell_quote,$(PLATFORM_LIBS) $(if $(filter win32,$(PLATFORM)),-lcrypt32)) \
  TLS_ENABLE_OPENSSL=$(ENABLE_OPENSSL) \
  TLS_ENABLE_MBEDTLS=$(ENABLE_MBEDTLS) \
  TLS_SYSTEM_MBEDTLS=$(SYSTEM_MBEDTLS) \
  TLS_OPENSSL_CFLAGS=$(call shell_quote,$(OPENSSL_CFLAGS)) \
  TLS_OPENSSL_LIBS=$(call shell_quote,$(TLS_OPENSSL_LIBS)) \
  TLS_CRYPTO_OBJS=$(call shell_quote,$(TLS_CRYPTO_OBJS)) \
  TLS_SYSTEM_CFLAGS=$(call shell_quote,$(SYSTEM_MBEDTLS_CFLAGS)) \
  TLS_SYSTEM_LIBS=$(call shell_quote,$(SYSTEM_MBEDTLS_LIBS)) \
  TLS_CC=$(call shell_quote,$(CC)) \
  TLS_MBEDTLS_CFLAGS=$(call shell_quote,$(MBEDTLS_CFLAGS)) \
  TLS_SOURCE=$(call shell_quote,$(MBEDTLS_SOURCE)) \
  TLS_DOWNLOAD=$(call shell_quote,$(MBEDTLS_DOWNLOAD)) \
  TLS_SECONDS='$(or $(OPENSSL_PROBE_SECONDS),120)' \
  TLS_DOWNLOAD_SECONDS='$(MBEDTLS_DOWNLOAD_SECONDS)' \
  TLS_BUILD_SECONDS='$(MBEDTLS_BUILD_SECONDS)' \
  HOST_CXX='$(HOST_CXX)' OWN_SHASUM='$(OWN_SHASUM)' \
  sh '$(TLS_MK_DIR)/tls-choose.sh')
endif

TLS_USED := $(filter openssl system own,$(subst +, ,$(firstword $(TLS_PROBE))))
TLS_MESSAGE := $(wordlist 2,999,$(TLS_PROBE))

ifeq ($(ENABLE_MBEDTLS)$(filter system own,$(TLS_USED)),1)
$(error ENABLE_MBEDTLS=1: no usable Mbed TLS: $(TLS_MESSAGE))
endif

ifndef CRYPTO_QUIET
$(info tls: $(if $(TLS_USED),,none: )$(TLS_MESSAGE))
endif

ifneq ($(filter openssl,$(TLS_USED)),)
MODULE_SRCS_tls += tls/openssl/openssl.cpp
TLS_FLAGS += -DOSXCROSS_TOOLS_TLS_OPENSSL=1
TLS_LIBS += $(TLS_OPENSSL_LIBS)
endif
ifneq ($(filter system own,$(TLS_USED)),)
MODULE_SRCS_tls += tls/mbedtls/mbedtls.cpp
TLS_FLAGS += -DOSXCROSS_TOOLS_TLS_MBEDTLS=1
TLS_LIBS += $(shell cat '$(TLS_PROBE_DIR)/$(filter system own,$(TLS_USED))/libs')
endif
ifeq ($(PLATFORM),win32)
TLS_LIBS += -lcrypt32
endif

ifeq ($(TLS_USED),)
# Without the names of the logs, which are paths of this machine.
TLS_HIDE_LOGS = s/ (see [^)]*)//g
TLS_REASON := $(shell printf '%s\n' $(call shell_quote,$(TLS_MESSAGE)) | sed '$(TLS_HIDE_LOGS)')
TLS_FLAGS += -DOSXCROSS_TOOLS_TLS_REASON='"$(TLS_REASON)"'
ifndef CRYPTO_QUIET
TLS_NOTICE = @echo "tls: built without TLS, so https does not work ($(TLS_REASON))." \
  "It needs OpenSSL or Mbed TLS (see common/docs/building.md)."
endif
endif
endif

# What changes the objects. Two libraries of the same version may have other
# headers.
TLS_CONFIG = $(TLS_PROBE)|$(OPENSSL_CFLAGS)|$(SYSTEM_MBEDTLS_CFLAGS)|$(MBEDTLS_SOURCE)
