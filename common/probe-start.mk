# Runs the tests of OpenSSL and of the system libraries that have no result yet
# at the same time (probes.mk). crypto.mk and external.mk, included after this
# file by library.mk, run the same commands one after the other; they then find
# the results. This only saves time: a test that did not run here, or whose
# result is out of date, runs there. The tests run at the same time also with
# make -j1.
#
# Uses COMMON_LIB_MODULES, CRYPTO_ROOT, CRYPTO_PROBE_DIR, THIRD_PARTY_PROBE_DIR
# and LZFSE.

PROBES_MISSING :=

ifneq ($(filter crypto,$(COMMON_LIB_MODULES)),)
include $(COMMON_LIB_HERE)crypto/openssl-flags.mk
ifneq ($(PROBE_COMMAND_openssl),)
ifeq ($(wildcard $(CRYPTO_PROBE_DIR)/openssl-probe/result),)
PROBES_MISSING += openssl
endif
endif
endif

# probe_missing: adds the library of SYSLIB_VAR if it has to be tested
define probe_missing
ifneq ($$(PROBE_COMMAND_$$(SYSLIB_NAME)),)
ifeq ($$(wildcard $$(THIRD_PARTY_PROBE_DIR)/system-probe/$$(SYSLIB_NAME)/result),)
PROBES_MISSING += $$(SYSLIB_NAME)
endif
endif
endef

ifneq ($(filter formats,$(COMMON_LIB_MODULES)),)
SYSLIB_VAR := LZMA
include $(COMMON_LIB_HERE)formats/third_party/system-flags.mk
$(eval $(probe_missing))
SYSLIB_VAR := LIBDEFLATE
include $(COMMON_LIB_HERE)formats/third_party/system-flags.mk
$(eval $(probe_missing))
SYSLIB_VAR := BZIP2
include $(COMMON_LIB_HERE)formats/third_party/system-flags.mk
$(eval $(probe_missing))
ifeq ($(LZFSE),1)
SYSLIB_VAR := LZFSE
include $(COMMON_LIB_HERE)formats/third_party/system-flags.mk
$(eval $(probe_missing))
endif
endif

# $(shell) returns when this make and all its tests have ended. MAKEFLAGS of
# the calling make must not reach it: its -j and its variables do not fit.
ifneq ($(strip $(PROBES_MISSING)),)
probe_quote = $(common_lib_sq)$(subst $(common_lib_sq),$(common_lib_sq)\$(common_lib_sq)$(common_lib_sq),$(1))$(common_lib_sq)
PROBES_RUN := $(shell \
  $(foreach p,$(PROBES_MISSING),PROBE_$(p)=$(call probe_quote,$(PROBE_COMMAND_$(p)))) \
  MAKEFLAGS= $(MAKE) --no-print-directory -j$(words $(PROBES_MISSING)) \
  -f $(COMMON_LIB_HERE)probes.mk $(PROBES_MISSING))
endif
