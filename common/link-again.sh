#!/bin/sh
#
# Builds a program once more without a library, after its link with an OpenSSL
# or Mbed TLS that passed its test failed (COMMON_LINK_AGAIN in library.mk).
#
# Usage: link-again.sh <make> <makefile> <program> <VARIABLE=0>
#
# common-link-again in library.mk builds the program and then says so if it has
# no TLS. CRYPTO_QUIET is empty for the lines about the new choice.
#
# The build without OpenSSL may take Mbed TLS and fail again; then this script
# runs once more in it. If the error has nothing to do with these libraries, it
# shows up again, and the build fails.

here=$(cd "$(dirname "$0")" && pwd) || exit 1

echo "linking $(basename "$3") failed (see above); building it once more" \
  "with $4" 1>&2

if [ -n "${OSXCROSS_TOOLS_LINK_AGAIN:-}" ]; then
  exec "$1" --no-print-directory -f "$2" "$4" CRYPTO_QUIET= \
    COMMON_LINK_PROGRAM="$3" common-link-again
fi

# One at a time: the programs of a Makefile share its files.
export OSXCROSS_TOOLS_LINK_AGAIN=1
exec sh "$here/lock.sh" "$(dirname "$2")/obj/link-again.lock" \
  "$1" --no-print-directory -f "$2" "$4" CRYPTO_QUIET= \
  COMMON_LINK_PROGRAM="$3" common-link-again
