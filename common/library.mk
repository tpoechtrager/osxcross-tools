# Builds the libraries of common/ for a tool, its tests or its fuzz targets.
# Included by their Makefiles after CXX is set:
#
#   COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
#   include $(COMMON)/library.mk
#   program: $(OBJS) $(COMMON_LIBS)
#           $(COMMON_LINK)$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(OBJS) \
#             $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) \
#             $(COMMON_LINK_AGAIN)
#
# Input variables:
#
#   COMMON_MODULES        the modules the tool uses; the modules they depend
#                         on are added (default: base)
#   COMMON_LIB_CXXFLAGS   the optimization, debug, sanitizer and coverage flags
#                         of the objects; -std, the warnings and the include
#                         path are added here
#   COMMON_PCH            1: compile with a precompiled header of standard
#                         headers, if it works with the compiler. The tools
#                         set it from PCH (default: 1). The tests and the fuzz
#                         targets do not, so that a missing #include is found.
#   COMMON_LIB_LINK_FLAGS the flags that the programs are linked with, for the
#                         test of OpenSSL (default: COMMON_LIB_CXXFLAGS and
#                         LDFLAGS)
#   CXX, CXXFLAGS and LDFLAGS (only for the test of an external library),
#   V
#
# Output variables:
#
#   TLS_NOTICE            the last command of the rule of "all" in a tool with
#                         the module tls: a notice if the build has no TLS, or
#                         empty
#   COMMON_LIBS           the library files in link order: a module before the
#                         modules it depends on
#   CXX_ID                changes with the version of CXX, for the .config
#                         files of the Makefiles
#   COMMON_PCH_FLAGS      the option for the precompiled header, to be added to
#                         the flags of the objects. Those have to have the same
#                         -std, warnings, THREAD_FLAGS, LARGEFILE_FLAGS and
#                         COMMON_LIB_CXXFLAGS as the objects of the libraries;
#                         only -I and dependency options may be added.
#   COMMON_PCH_FILE       the file that the objects depend on for it
#   COMMON_LIB_LIBS       the system libraries that the modules need (liblzma,
#                         libdeflate and libbz2 if they are not built); link
#                         them after COMMON_LIBS
#   COMMON_LINK, COMMON_LINK_AGAIN
#                         the start and the end of the command that links a
#                         program. If it fails with an OpenSSL or Mbed TLS that
#                         the build chose itself, they build the program once
#                         more without it (link-again.sh). The objects of the
#                         programs must not depend on that choice, because this
#                         happens next to the other commands of the build.
#
# Each library is built by a make of its own (library-build.mk) into
# common/obj/<target of CXX>/<key>/ (COMMON_LIB_OBJ=<dir> replaces common/obj).
# The key is a checksum of the compiler and its version, the flags and the
# source list. Tools with the same compiler and flags share the objects;
# another compiler or other flags get a directory of their own, so that nothing
# is linked twice or rebuilt by every switch. The make of the library decides
# what to compile from its own .d files, so the library files depend on FORCE:
# a tool links again only if the file changed.
#
# The modules and what they depend on:
#
#   resources formats/resources/ (libosxcross-tools-resources.a), needs base
#            only, unlike formats.
#   codesign codesign/ (libosxcross-tools-codesign.a), needs crypto and
#            base.
#   formats  formats/ (libosxcross-tools-formats.a), needs crypto and base.
#            The libraries it uses are in formats/external.mk (SYSTEM_LZMA,
#            SYSTEM_LIBDEFLATE, SYSTEM_BZIP2, XZ_SOURCE, ...)
#   tls      tls/ (libosxcross-tools-tls.a), needs base. The backends are
#            chosen in tls/tls.mk (ENABLE_OPENSSL, ENABLE_MBEDTLS,
#            SYSTEM_MBEDTLS, MBEDTLS_SOURCE); there may be none. Only the
#            tools that use https take this module, because it links libssl or
#            downloads Mbed TLS.
#   crypto   crypto/ (libosxcross-tools-crypto.a), needs base. The
#            backends are chosen in crypto/crypto.mk (ENABLE_OPENSSL,
#            OPENSSL_CFLAGS, OPENSSL_LIBS, BUILTIN, CRYPTO); the result of
#            the test of OpenSSL is part of the key.
#   base     base/ with plist/, util/, platform/, http/, json/, xml/,
#            macho/, hmap/ and udif/ (libosxcross-tools-base.a)

# The rules below must not become the default goal of the including Makefile.
COMMON_LIB_GOAL := $(.DEFAULT_GOAL)

COMMON_LIB_HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
COMMON_LIB_REPO := $(abspath $(COMMON_LIB_HERE)..)

include $(COMMON_LIB_HERE)sources.mk
include $(COMMON_LIB_HERE)compiler.mk

# "make clean" alone needs no library, so nothing below asks the compiler or
# the system for it.
ifeq ($(CLEAN_ONLY),)

# All modules in link order, and the modules that each one needs.
COMMON_LIB_ORDER = formats resources codesign tls crypto base
COMMON_LIB_DEPS_formats = crypto base
COMMON_LIB_DEPS_codesign = crypto base
COMMON_LIB_DEPS_resources = base
COMMON_LIB_DEPS_crypto = base
COMMON_LIB_DEPS_tls = base
COMMON_LIB_DEPS_base =

COMMON_MODULES ?= base
common_lib_closure = $(foreach m,$(1),$(m) $(call common_lib_closure,$(COMMON_LIB_DEPS_$(m))))
COMMON_LIB_UNKNOWN := $(filter-out $(COMMON_LIB_ORDER),$(COMMON_MODULES))
ifneq ($(COMMON_LIB_UNKNOWN),)
$(error unknown common module: $(COMMON_LIB_UNKNOWN))
endif
COMMON_LIB_MODULES := $(filter $(call common_lib_closure,$(COMMON_MODULES)),$(COMMON_LIB_ORDER))

COMMON_LIB_FLAGS = -std=c++11 -Wall -Wextra -MD -MP -I$(COMMON_LIB_REPO) \
                   $(THREAD_FLAGS) $(LARGEFILE_FLAGS) $(COMMON_LIB_CXXFLAGS)
COMMON_LIB_LINK_FLAGS ?= $(COMMON_LIB_CXXFLAGS) $(LDFLAGS)

COMMON_LIB_TARGET := $(or $(strip $(TARGET_MACHINE)),unknown)
COMMON_LIB_OBJ ?= $(COMMON_LIB_HERE)obj

# Changes with the version of the compiler, so that an update under the same
# path builds everything again. A distribution may build GCC again without
# another version; the size of cc1plus (Clang has none) shows that.
CXX_ID_COMMAND = { LC_ALL=C $(CXX) --version; \
                   f=$$($(CXX) -print-prog-name=cc1plus); \
                   [ ! -f "$$f" ] || wc -c < "$$f"; } 2>/dev/null | \
                 cksum | tr ' ' -
CXX_ID := $(call once,cxx_id,$(COMPILER_INPUT),$(CXX_ID_COMMAND))

# Where the results of the tests of the external libraries are kept: one
# directory for each compiler and set of flags, so that tools with other flags
# do not run the tests again and again.
COMMON_LIB_PROBE_DIR := $(COMMON_LIB_OBJ)/$(COMMON_LIB_TARGET)/probe-$(call once_cksum,probe,$(CXX)|$(CXX_ID)|$(CXXFLAGS)|$(LDFLAGS))

# The precompiled header (pch/build-pch.sh), shared like the libraries by all
# tools with the same compiler and flags. COMMON_PCH_FILE is a response file;
# it is empty if the precompiled header does not work, and it changes, and with
# it the objects, only if the header was built again.
COMMON_PCH ?=
COMMON_PCH_FILE :=
COMMON_PCH_FLAGS :=
ifeq ($(strip $(COMMON_PCH)),1)
COMMON_PCH_CXXFLAGS = -std=c++11 -Wall -Wextra $(THREAD_FLAGS) \
                      $(LARGEFILE_FLAGS) $(COMMON_LIB_CXXFLAGS)
COMMON_PCH_DIR := $(COMMON_LIB_OBJ)/$(COMMON_LIB_TARGET)/pch-$(call once_cksum,pch,$(CXX)|$(CXX_ID)|$(PLATFORM)|$(COMMON_PCH_CXXFLAGS))
COMMON_PCH_FILE := $(COMMON_PCH_DIR)/flags
COMMON_PCH_FLAGS := @$(COMMON_PCH_FILE)
endif

# Whether a module can use it: the flags of its external libraries (from
# pkg-config or the user) may only add include paths and our own defines.
# Others, such as -pthread, would not match the precompiled header.
common_lib_pch = $(if $(filter-out -I% -DOSXCROSS_TOOLS_% -DLZMA_API_STATIC,$(1)),,$(COMMON_PCH_FILE))

# Where crypto.mk and external.mk keep the objects and results of their tests.
# Those that have to run, run at the same time.
CRYPTO_ROOT = $(COMMON_LIB_REPO)
OPENSSL_PROBE_ROOT = $(COMMON_LIB_OBJ)/$(COMMON_LIB_TARGET)
THIRD_PARTY_PROBE_DIR = $(COMMON_LIB_PROBE_DIR)
include $(COMMON_LIB_HERE)probe-start.mk

# Flags and libraries of the modules that use external libraries.
COMMON_LIB_FLAGS_base = $(COMMON_LIB_FLAGS)
COMMON_LIB_CONFIG_base =
COMMON_LIB_PCH_base = $(COMMON_PCH_FILE)
COMMON_LIB_LIBS :=
CRYPTO_FLAGS =
ifneq ($(filter crypto,$(COMMON_LIB_MODULES)),)
# The make of the library gets the result of the test of OpenSSL from here.
THIRD_PARTY_SRC_ROOT = $(COMMON_LIB_OBJ)
include $(COMMON_LIB_HERE)crypto/crypto.mk
COMMON_LIB_FLAGS_crypto = $(COMMON_LIB_FLAGS) $(CRYPTO_FLAGS)
COMMON_LIB_CONFIG_crypto = $(CRYPTO_CONFIG)
COMMON_LIB_PCH_crypto = $(call common_lib_pch,$(CRYPTO_FLAGS))
COMMON_LIB_LIBS_crypto := $(CRYPTO_LIBS)
else
COMMON_LIB_FLAGS_crypto =
COMMON_LIB_CONFIG_crypto =
COMMON_LIB_LIBS_crypto :=
endif
ifneq ($(filter formats,$(COMMON_LIB_MODULES)),)
# The third-party makefiles decide here, and again in the make of the library,
# between the system library and the pinned version; the test of a system
# library runs once (its result is kept in obj/<target>/).
THIRD_PARTY_OBJ = $(COMMON_LIB_OBJ)/$(COMMON_LIB_TARGET)
THIRD_PARTY_SRC_ROOT = $(COMMON_LIB_OBJ)
include $(COMMON_LIB_HERE)formats/external.mk
COMMON_LIB_FLAGS_formats = $(COMMON_LIB_FLAGS) $(FORMATS_CPPFLAGS)
COMMON_LIB_CONFIG_formats = $(FORMATS_CONFIG)
COMMON_LIB_PCH_formats = $(call common_lib_pch,$(FORMATS_CPPFLAGS))
COMMON_LIB_LIBS := $(FORMATS_LIBS)
else
COMMON_LIB_FLAGS_formats =
COMMON_LIB_CONFIG_formats =
endif
TLS_NOTICE =
ifneq ($(filter tls,$(COMMON_LIB_MODULES)),)
TLS_OBJ = $(COMMON_LIB_OBJ)
TLS_TARGET = $(COMMON_LIB_TARGET)
include $(COMMON_LIB_HERE)crypto/openssl-flags.mk
include $(COMMON_LIB_HERE)tls/tls.mk
COMMON_LIB_FLAGS_tls = $(COMMON_LIB_FLAGS) $(TLS_FLAGS)
COMMON_LIB_CONFIG_tls = $(TLS_CONFIG)
COMMON_LIB_PCH_tls = $(call common_lib_pch,$(TLS_FLAGS))
COMMON_LIB_LIBS += $(TLS_LIBS)
endif
COMMON_LIB_FLAGS_resources = $(COMMON_LIB_FLAGS)
COMMON_LIB_CONFIG_resources =
COMMON_LIB_PCH_resources = $(COMMON_PCH_FILE)
COMMON_LIB_FLAGS_codesign = $(COMMON_LIB_FLAGS)
COMMON_LIB_CONFIG_codesign =
COMMON_LIB_PCH_codesign = $(COMMON_PCH_FILE)
COMMON_LIB_LIBS += $(COMMON_LIB_LIBS_crypto)
# The threads of base/platform are linked into a tool also when it only calls
# platform::sleepMilliseconds(), which is in the same file.
COMMON_LIB_LIBS += $(THREAD_FLAGS)

# The key of a module: a POSIX cksum of everything that changes its objects
# (not the place of the repository, so that a copy of the tree reuses them).
common_lib_key = $(call once_cksum,key_$(1),$(CXX)|$(CXX_ID)|$(PLATFORM)|$(filter-out -I$(COMMON_LIB_REPO),$(COMMON_LIB_FLAGS_$(1)))|$(COMMON_LIB_CONFIG_$(1))|$(MODULE_SRCS_$(1))$(if $(COMMON_LIB_PCH_$(1)),|pch))

$(foreach m,$(COMMON_LIB_MODULES),$(eval COMMON_LIB_DIR_$(m) := $(COMMON_LIB_OBJ)/$(COMMON_LIB_TARGET)/$(call common_lib_key,$(m))))
COMMON_LIBS = $(foreach m,$(COMMON_LIB_MODULES),$(COMMON_LIB_DIR_$(m))/libosxcross-tools-$(m).a)

# The root lists the libraries that it has just built in OSXCROSS_TOOLS_BUILT,
# for the make in OSXCROSS_TOOLS_BUILT_IN, that of a tool. This make does not
# check them again. With another compiler or other flags, they are other files.
common_built = $(if $(call once_same,$(value OSXCROSS_TOOLS_BUILT_IN),$(CURDIR)),$(if $(filter $(1),$(value OSXCROSS_TOOLS_BUILT)),$(wildcard $(1))))

ifneq ($(COMMON_PCH_FILE),)
ifeq ($(call common_built,$(COMMON_PCH_FILE)),)
$(COMMON_PCH_FILE): export PCH_CXX = $(CXX)
$(COMMON_PCH_FILE): export PCH_FLAGS = $(COMMON_PCH_CXXFLAGS)
$(COMMON_PCH_FILE): export PCH_LDFLAGS = $(LDFLAGS)
$(COMMON_PCH_FILE): export PCH_LIBS = $(PLATFORM_LIBS)
$(COMMON_PCH_FILE): export PCH_PLATFORM = $(PLATFORM)
$(COMMON_PCH_FILE): FORCE
	@sh $(COMMON_LIB_HERE)lock.sh $(COMMON_PCH_DIR).lock \
	  sh $(COMMON_LIB_HERE)pch/build-pch.sh $(COMMON_PCH_DIR)
endif
endif

# The compiler and the flags go through the environment, so that quotes in them
# do not matter.
define common_lib_rule
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_CXX := $$(CXX)
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_FLAGS := $$(COMMON_LIB_FLAGS_$(1))
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_PCH := $$(COMMON_LIB_PCH_$(1))
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_PROBE_CXXFLAGS := $$(CXXFLAGS)
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_PROBE_LDFLAGS := $$(LDFLAGS)
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: export COMMON_LIB_PROBE_DIR := $$(COMMON_LIB_PROBE_DIR)
$(COMMON_LIB_DIR_$(1))/libosxcross-tools-$(1).a: $$(COMMON_LIB_PCH_$(1)) FORCE
	@sh $(COMMON_LIB_HERE)lock.sh $(COMMON_LIB_DIR_$(1)).lock \
	  $$(MAKE) --no-print-directory -f $(COMMON_LIB_HERE)library-build.mk \
	  MODULE=$(1) LIB_DIR=$(COMMON_LIB_DIR_$(1)) PLATFORM=$$(PLATFORM) \
	  THIRD_PARTY_SRC_ROOT=$(COMMON_LIB_OBJ) SYSLIB_QUIET=1 CRYPTO_QUIET=1 V=$$(or $$(V),1)
endef
$(foreach m,$(COMMON_LIB_MODULES),\
  $(if $(call common_built,$(COMMON_LIB_DIR_$(m))/libosxcross-tools-$(m).a),,\
    $(eval $(call common_lib_rule,$(m)))))

# The make of the crypto library takes the choice of the backends from the
# environment. It is exported for that rule only: the root Makefile must not
# pass its choice to the Makefiles of the tools, which have defaults of their
# own.
ifneq ($(filter crypto,$(COMMON_LIB_MODULES)),)
define common_lib_crypto_export
$(COMMON_LIB_DIR_crypto)/libosxcross-tools-crypto.a: export $(1) := $$($(1))
endef
$(foreach v,ENABLE_OPENSSL BUILTIN CRYPTO CRYPTO_MD5_ONLY OPENSSL_CFLAGS \
  OPENSSL_LIBS OPENSSL_PROBE OPENSSL_PROBE_DIR,\
  $(eval $(call common_lib_crypto_export,$(v))))
endif

ifneq ($(filter tls,$(COMMON_LIB_MODULES)),)
define common_lib_tls_export
$(COMMON_LIB_DIR_tls)/libosxcross-tools-tls.a: export $(1) := $$($(1))
endef
$(foreach v,ENABLE_OPENSSL OPENSSL_CFLAGS TLS_PROBE_DIR TLS_USED MODULE_SRCS_tls,\
  $(eval $(call common_lib_tls_export,$(v))))
endif

# The makes that this one runs, such as those of the tools in the root, do not
# test the libraries again if they use the same flags.
ifneq ($(OPENSSL_PROBE),)
export OSXCROSS_TOOLS_OPENSSL_PROBE := $(OPENSSL_PROBE)
export OSXCROSS_TOOLS_OPENSSL_PROBE_FOR := $(OPENSSL_PROBE_FOR)
endif
ifneq ($(TLS_PROBE),)
export OSXCROSS_TOOLS_TLS_PROBE := $(TLS_PROBE)
export OSXCROSS_TOOLS_TLS_PROBE_FOR := $(TLS_PROBE_FOR)
endif

# The + gives the jobs of this make to the one of link-again.sh, but it would
# also run the command in a make -n.
COMMON_LINK =
COMMON_LINK_AGAIN =
COMMON_LINK_WITHOUT := $(or \
  $(if $(filter auto,$(ENABLE_OPENSSL)),$(if $(OPENSSL_USED)$(filter openssl,$(TLS_USED)),ENABLE_OPENSSL=0)),\
  $(if $(filter auto,$(SYSTEM_MBEDTLS)),$(if $(filter system,$(TLS_USED)),SYSTEM_MBEDTLS=0)),\
  $(if $(filter auto,$(ENABLE_MBEDTLS)),$(if $(filter own,$(TLS_USED)),ENABLE_MBEDTLS=0)))
ifneq ($(COMMON_LINK_WITHOUT),)
COMMON_LINK = $(if $(findstring n,$(firstword -$(MAKEFLAGS))),,+)
COMMON_LINK_AGAIN = || sh $(COMMON_LIB_HERE)link-again.sh $(MAKE) \
  $(abspath $(firstword $(MAKEFILE_LIST))) $@ $(COMMON_LINK_WITHOUT)
endif

# Run by link-again.sh. The notice comes from the last of these makes: the
# others chose a library.
.PHONY: common-link-again
common-link-again: $(COMMON_LINK_PROGRAM)
	$(TLS_NOTICE)

.PHONY: FORCE
FORCE:

endif

.DEFAULT_GOAL := $(COMMON_LIB_GOAL)
