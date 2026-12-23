# Makes the Apple root certificates of manifest.txt available to
# formats/archive/apple-roots.cpp, and they and the intermediates of
# intermediates.txt to crypto/identity/apple-certificates.cpp (see
# README.md). Included by external.mk and crypto.mk, whose includers set
# THIRD_PARTY_SRC_ROOT. They then use:
#
#   APPLE_ROOTS_CPPFLAGS  the include path of the generated
#                         apple-roots/apple-roots.inc and
#                         apple-roots/apple-intermediates.inc
#
# Variables:
#
#   APPLE_ROOTS_SOURCE=<directory>
#                  take the certificates from this directory instead of
#                  downloading them; their SHA-256 is checked as well
#   OFFLINE=1      never download; the certificates must be in the
#                  download directory or in APPLE_ROOTS_SOURCE
#   UPDATE_CERTS=1 compare the certificates with Apple's published files
#                  now, not only once a week, and fail on a difference

ifndef APPLE_ROOTS_MK
APPLE_ROOTS_MK = 1

APPLE_ROOTS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

# Kept outside of obj/, so that "make clean" does not download them again.
APPLE_ROOTS_DOWNLOAD := $(APPLE_ROOTS_DIR)/download
APPLE_ROOTS_OUT := $(THIRD_PARTY_SRC_ROOT)/apple-roots
APPLE_ROOTS_CPPFLAGS := -I$(THIRD_PARTY_SRC_ROOT)

ifneq ($(MAKECMDGOALS),clean)
APPLE_ROOTS_FETCH := $(shell APPLE_ROOTS_SOURCE='$(APPLE_ROOTS_SOURCE)' \
                     OFFLINE='$(OFFLINE)' UPDATE_CERTS='$(UPDATE_CERTS)' \
                     HOST_CXX='$(HOST_CXX)' \
                     OWN_SHASUM='$(OWN_SHASUM)' MAKE='$(MAKE)' \
                     sh '$(APPLE_ROOTS_DIR)/fetch-roots.sh' \
                     '$(APPLE_ROOTS_DOWNLOAD)' '$(APPLE_ROOTS_OUT)' 1>&2 || \
                     echo failed)
ifneq ($(APPLE_ROOTS_FETCH),)
$(error cannot make the Apple root certificates available (see above))
endif
endif

endif
