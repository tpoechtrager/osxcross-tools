#!/usr/bin/env bash
#
# The reference for xc-sdk-gen: what OSXCross's gen_sdk_package.sh makes from
# an Xcode .xip, in a lighter way than gen_sdk_package_pbzx.sh (which needs
# the programs xar and pbzx and the whole Xcode on disk). Python writes the
# cpio archive of the .xip to a pipe, cpio extracts only the SDKs and the
# parts of the toolchain that gen_sdk_package.sh uses, and the script runs
# with SDK_PLATFORMS=all.
#
# In the cpio archive of an .xip, only the first of the hard links of a file
# has the data; the others have the bytes "NULLcanary" and zeros, and cpio -i
# links them to the first. If the first is not extracted because its name does
# not match a pattern, the link that is extracted has the placeholder as its
# content. The Developer/usr/share/man files of Xcode are such first links of
# the man pages of the SDK, so they are extracted too, and the script fails
# if a file with the placeholder is left.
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
(cd "$work/x" && python3 -I "$here/xip2cpio.py" "$xip" |
  cpio -idm --quiet --no-absolute-filenames \
    '*/Platforms/*/Developer/SDKs/*' \
    '*/XcodeDefault.xctoolchain/usr/include/c++/*' \
    '*/XcodeDefault.xctoolchain/usr/lib/c++/*' \
    '*/XcodeDefault.xctoolchain/usr/share/man/*' \
    '*/Contents/Developer/usr/share/man/*')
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
