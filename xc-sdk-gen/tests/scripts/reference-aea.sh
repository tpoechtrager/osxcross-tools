#!/usr/bin/env bash
#
# The reference for xc-sdk-gen with an Xcode .aea: aea2tree.py extracts the
# SDKs and the parts of the toolchain that gen_sdk_package.sh uses (with
# Python, without the C++ code of the tool), and the script runs with
# SDK_PLATFORMS=all. See reference.sh for the .xip.
#
# Usage: reference-aea.sh <file.aea> <work dir> [<gen_sdk_package.sh>]
#
# The tarballs are in <work dir>/out/, the extracted files in <work dir>/x/.

set -e

aea=$1
work=$2
gen=${3:-$HOME/dev/osxcross/tools/gen_sdk_package.sh}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

rm -rf "$work"
mkdir -p "$work/x" "$work/out"
start=$(date +%s.%N)
python3 -I "$here/aea2tree.py" "$aea" "$work/x"
extracted=$(date +%s.%N)
(cd "$work/out" && env -i PATH="$PATH" HOME="$HOME" XCODEDIR="$work/x" \
  SDK_PLATFORMS=${SDK_PLATFORMS:-all} "$gen" > "$work/gen.log" 2>&1)
end=$(date +%s.%N)
echo "extract $(echo "$extracted - $start" | bc) s," \
     "gen_sdk_package.sh $(echo "$end - $extracted" | bc) s," \
     "total $(echo "$end - $start" | bc) s"
