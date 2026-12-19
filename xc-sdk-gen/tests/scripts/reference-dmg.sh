#!/usr/bin/env bash
#
# The reference for .dmg input: what OSXCross's gen_sdk_package_p7zip.sh does
# (7z extracts the Platforms and the toolchain of the Xcode, or the installer
# packages of an old image, then gen_sdk_package.sh makes the tarballs), with
# two differences: all platforms are extracted, and what 7z gets wrong is
# repaired from its own output (fix-extracted.py: hard links, symbolic links
# that it refuses, absolute link targets).
#
# Usage: reference-dmg.sh <image.dmg> <work dir> <xc-unpack> [<gen_sdk_package.sh>]
#
# The tarballs (and copied packages) are in <work dir>/out/, the extracted
# files in <work dir>/x/. The times of the steps go to the standard output.

set -e

image=$1
work=$2
tool=$3
gen=${4:-$HOME/dev/osxcross/tools/gen_sdk_package.sh}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

rm -rf "$work"
mkdir -p "$work/x" "$work/out"
start=$(date +%s.%N)
# 7z exits with 2 for the symbolic links that it does not write.
(cd "$work/x" && 7z x -snl -snld -y \
  "$image" '*/Xcode*.app/Contents/Developer/Platforms' \
  '*/Xcode*.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain' \
  '*/*Private Data*/*' > "$work/7z.log" 2>&1) || [ $? -eq 2 ]

if [ -z "$(find "$work/x" -maxdepth 4 -name '*.platform' -print -quit)" ]; then
  # An old image: the packages.
  (cd "$work/x" && 7z x -snl -snld -y "$image" '*/Packages/MacOSX*.pkg' \
    >> "$work/7z.log" 2>&1) || [ $? -eq 2 ]
fi

if [ -z "$(ls "$work/x")" ]; then
  echo "reference-dmg.sh: 7z extracted nothing (no Xcode application and no" \
       "SDK package in the image)" >&2
  exit 1
fi

# What 7z leaves wrong.
"$tool" ls --raw "$image" 2>/dev/null |
  python3 -I "$here/fix-extracted.py" "$work/x" "$work/7z.log"
extracted=$(date +%s.%N)

top=$(ls "$work/x" | head -n1)

if [ -z "$top" ]; then
  echo "reference-dmg.sh: 7z extracted nothing" >&2
  exit 1
fi

(cd "$work/out" && env -i PATH="$PATH" HOME="$HOME" XCODEDIR="$work/x/$top" \
  SDK_PLATFORMS=${SDK_PLATFORMS:-all} "$gen" > "$work/gen.log" 2>&1) || true
end=$(date +%s.%N)
echo "extract $(echo "$extracted - $start" | bc) s," \
     "gen_sdk_package.sh $(echo "$end - $extracted" | bc) s," \
     "total $(echo "$end - $start" | bc) s"
