#!/bin/sh
#
# Builds a program once more without OpenSSL, after its link with an OpenSSL
# that passed its test failed (COMMON_LINK_AGAIN in library.mk).
#
# Usage: link-again.sh <make> <makefile> <program>
#
# If the error has nothing to do with OpenSSL, it shows up again, and the build
# fails.

here=$(cd "$(dirname "$0")" && pwd) || exit 1

echo "crypto: linking $(basename "$3") with OpenSSL failed (see above);" \
  "building it once more with ENABLE_OPENSSL=0" 1>&2

# One at a time: the programs of a Makefile share its files.
exec sh "$here/lock.sh" "$(dirname "$2")/obj/link-again.lock" \
  "$1" --no-print-directory -f "$2" ENABLE_OPENSSL=0 "$3"
