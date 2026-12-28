# Makes the Apple root certificates of roots.txt available to
# formats/archive/apple-roots.cpp, and they and the intermediates of
# intermediates.txt to crypto/identity/apple-certificates.cpp (see
# README.md). Included by external.mk and crypto.mk, whose includers set
# THIRD_PARTY_SRC_ROOT. They then use:
#
#   APPLE_ROOTS_CPPFLAGS  the include path of the generated
#                         apple-roots/apple-roots.inc and
#                         apple-roots/apple-intermediates.inc

ifndef APPLE_ROOTS_MK
APPLE_ROOTS_MK = 1

APPLE_ROOTS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
APPLE_ROOTS_OUT := $(THIRD_PARTY_SRC_ROOT)/apple-roots
APPLE_ROOTS_CPPFLAGS := -I$(THIRD_PARTY_SRC_ROOT)

ifneq ($(MAKECMDGOALS),clean)
APPLE_ROOTS_TABLES := $(shell sh '$(APPLE_ROOTS_DIR)/make-tables.sh' \
                      '$(APPLE_ROOTS_DIR)' '$(APPLE_ROOTS_OUT)' 1>&2 || \
                      echo failed)
ifneq ($(APPLE_ROOTS_TABLES),)
$(error cannot make the tables of the Apple certificates (see above))
endif
endif

endif
