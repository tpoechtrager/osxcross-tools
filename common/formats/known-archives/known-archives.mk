# Makes the table of known Xcode archives of manifest.tsv available to
# formats/archive/known-archives.cpp (see README.md). Included by external.mk,
# which sets THIRD_PARTY_SRC_ROOT. The table is then in
# $(THIRD_PARTY_SRC_ROOT)/known-archives/known-archives.inc; it sets
# KNOWN_ARCHIVES_CPPFLAGS, the include path for it. The manifest is read at every make run;
# the table changes, and its users are compiled again, only if the manifest
# does.

KNOWN_ARCHIVES_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
KNOWN_ARCHIVES_OUT := $(THIRD_PARTY_SRC_ROOT)/known-archives
KNOWN_ARCHIVES_CPPFLAGS := -I$(THIRD_PARTY_SRC_ROOT)

ifneq ($(MAKECMDGOALS),clean)
KNOWN_ARCHIVES_MAKE := $(shell sh '$(KNOWN_ARCHIVES_DIR)/make-table.sh' \
                       '$(KNOWN_ARCHIVES_DIR)/manifest.tsv' \
                       '$(KNOWN_ARCHIVES_OUT)' 1>&2 || echo failed)
ifneq ($(KNOWN_ARCHIVES_MAKE),)
$(error cannot make the table of known archives (see above))
endif
endif
