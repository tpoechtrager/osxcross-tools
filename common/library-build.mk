# Builds one library of common/. Run by library.mk, which sets MODULE
# (formats, resources, codesign, tls, crypto or base), LIB_DIR (the variant
# directory) and V, and passes the compiler and the flags in COMMON_LIB_CXX and COMMON_LIB_FLAGS,
# and in COMMON_LIB_PCH the file with the option for the precompiled header, if
# it is used.

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))

# Not CXX itself: it may be make's default g++ here, and sources.mk asks it for
# the target.
CXX := $(COMMON_LIB_CXX)
include $(HERE)sources.mk

# The flags of the tests of the external libraries are those of the tool.
CXXFLAGS := $(COMMON_LIB_PROBE_CXXFLAGS)
LDFLAGS := $(COMMON_LIB_PROBE_LDFLAGS)

# The archiver that matches the compiler, unless AR is set (find-ar.sh).
ifeq ($(origin AR),default)
AR := $(shell $(HERE)find-ar.sh '$(firstword $(COMMON_LIB_CXX))')
endif

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

LIB = $(LIB_DIR)/libosxcross-tools-$(MODULE).a
OBJS = $(addprefix $(LIB_DIR)/o/,$(MODULE_SRCS_$(MODULE):.cpp=.o))

ifeq ($(MODULE),crypto)
CRYPTO_ROOT = $(abspath $(HERE)..)
include $(HERE)crypto/crypto.mk
endif

# The external libraries of a module are built into the archive.
ifeq ($(MODULE),formats)
THIRD_PARTY_OBJ = $(LIB_DIR)/o
THIRD_PARTY_PROBE_DIR = $(COMMON_LIB_PROBE_DIR)
include $(HERE)formats/external.mk
OBJS += $(FORMATS_OBJS)
endif

MAKEFLAGS += -r
.PHONY: all
all: $(LIB)
	@:

# make -n does not build the precompiled header. Without a rule for its file, it
# would find no rule for the objects either.
ifneq ($(COMMON_LIB_PCH),)
$(COMMON_LIB_PCH):
endif

$(LIB_DIR)/o/%.o: $(HERE)%.cpp $(COMMON_LIB_PCH)
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(COMMON_LIB_CXX) $(COMMON_LIB_FLAGS) $(addprefix @,$(COMMON_LIB_PCH)) -c -o $@ $<

ifeq ($(MODULE)$(OPENSSL_USED),crypto1)
OPENSSL_OBJ = $(LIB_DIR)/o/crypto/openssl/openssl.o
ifeq ($(ENABLE_OPENSSL),auto)
# The test has compiled it already, and this object is known to work.
$(OPENSSL_OBJ): $(OPENSSL_PROBE_DIR)/crypto/openssl/openssl.o
	@mkdir -p $(@D)
	$(Q)cp $< $@
else
# The only object with the flags of OpenSSL. They may not fit the precompiled
# header.
$(OPENSSL_OBJ): $(HERE)crypto/openssl/openssl.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(COMMON_LIB_CXX) $(COMMON_LIB_FLAGS) $(OPENSSL_CFLAGS) -c -o $@ $<
endif
endif

# The same for the backends of TLS. library.mk passes the sources and what is
# used (tls/tls.mk).
ifeq ($(MODULE),tls)
TLS_OBJS = $(LIB_DIR)/o/tls
ifeq ($(ENABLE_OPENSSL),1)
$(TLS_OBJS)/openssl/openssl.o: $(HERE)tls/openssl/openssl.cpp
	@mkdir -p $(@D)
	$(call show,CXX $(notdir $<))
	$(Q)$(COMMON_LIB_CXX) $(COMMON_LIB_FLAGS) $(OPENSSL_CFLAGS) -c -o $@ $<
else
$(TLS_OBJS)/openssl/openssl.o: $(TLS_PROBE_DIR)/openssl/tls/openssl/openssl.o
	@mkdir -p $(@D)
	$(Q)cp $< $@
endif
$(TLS_OBJS)/mbedtls/mbedtls.o: $(TLS_PROBE_DIR)/$(filter system own,$(TLS_USED))/tls/mbedtls/mbedtls.o
	@mkdir -p $(@D)
	$(Q)cp $< $@
endif

# The archive is written again from all objects, so that an object that left
# the source list leaves the archive.
$(LIB): $(OBJS)
	$(call show,AR  $(notdir $@))
	$(Q)rm -f $@ && $(AR) rcs $@ $(OBJS)

-include $(OBJS:.o=.d)
