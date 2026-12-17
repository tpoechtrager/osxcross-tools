#!/usr/bin/env bash
#
# The reference for xc-sdk-gen: what OSXCross's gen_sdk_package.sh makes from
# an Xcode .xip, in a lighter way than gen_sdk_package_pbzx.sh (which needs
# the programs xar and pbzx and the whole Xcode on disk). Python writes the
# cpio archive of the .xip to a pipe, with only the SDKs and the parts of the
# toolchain that gen_sdk_package.sh uses and the first links of their hard
# links (see xip2cpio.py), cpio extracts it, and the script runs with
# SDK_PLATFORMS=all. The script fails if a file with the placeholder bytes of
# a hard link is left.
#
# Usage: reference.sh <file.xip> <work dir> [<gen_sdk_package.sh>]
#
# The tarballs are in <work dir>/out/, the extracted files in <work dir>/x/.
# The times of the steps go to the standard output.

set -e

xip=$1
work=$2
gen=${3:-$HOME/dev/osxcross/tools/gen_sdk_package.sh}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

rm -rf "$work"
mkdir -p "$work/x" "$work/out"
start=$(date +%s.%N)
(cd "$work/x" && python3 -I "$here/xip2cpio.py" --sdks "$xip" |
  cpio -idm --quiet --no-absolute-filenames)
extracted=$(date +%s.%N)
if grep -rlaq '^NULLcanary' "$work/x"; then
  echo "reference.sh: extracted files have placeholder data (hard links" \
       "whose first link was not extracted):" >&2
  grep -rla '^NULLcanary' "$work/x" | head -5 >&2
  exit 1
fi
(cd "$work/out" && env -i PATH="$PATH" HOME="$HOME" XCODEDIR="$work/x" \
  SDK_PLATFORMS=${SDK_PLATFORMS:-all} "$gen" > "$work/gen.log" 2>&1)
end=$(date +%s.%N)
echo "extract $(echo "$extracted - $start" | bc) s," \
     "gen_sdk_package.sh $(echo "$end - $extracted" | bc) s," \
     "total $(echo "$end - $start" | bc) s"
