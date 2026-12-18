#!/usr/bin/env bash
#
# The reference for xc-sdk-gen with a Command Line Tools .dmg: the extraction of
# gen_sdk_package_tools_dmg.sh with independent tools (7z for the image,
# bsdtar for the XAR archive of the package, pbzx2cpio.py in the place of
# pbzx, cpio -i), then gen_sdk_package.sh with XCODE_TOOLS=1, which is what
# gen_sdk_package_tools.sh runs.
#
# Usage: reference-clt.sh <file.dmg> <work dir> [<gen_sdk_package.sh>]
#
# The tarballs are in <work dir>/out/, the extracted files in <work dir>/x/.

set -e

dmg=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
work=$(mkdir -p "$2" && cd "$2" && pwd)
gen=${3:-$HOME/dev/osxcross/tools/gen_sdk_package.sh}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

rm -rf "$work"
mkdir -p "$work/img" "$work/pkg" "$work/x" "$work/out"
start=$(date +%s.%N)
7z x -y -o"$work/img" "$dmg" '*/Command Line Tools*.pkg' > "$work/7z.log"
pkg=$(find "$work/img" -name 'Command Line Tools*.pkg' | head -n 1)
[ -n "$pkg" ] || { echo "reference-clt.sh: no package in the image" >&2; exit 1; }
bsdtar -xf "$pkg" -C "$work/pkg"
for p in "$work"/pkg/*.pkg; do
  python3 -I "$here/pbzx2cpio.py" "$p/Payload" |
    (cd "$work/x" && cpio -idm --quiet --no-absolute-filenames)
done
extracted=$(date +%s.%N)
if [ ! -d "$work/x/Library/Developer/CommandLineTools/SDKs" ]; then
  echo "reference-clt.sh: no SDKs directory (an image without SDK)" >&2
  exit 3
fi
# cpio makes directories with the modes of the archive; a read-only one
# must not stop the script.
chmod -R u+rwX "$work/x"
(cd "$work/out" && env -i PATH="$PATH" HOME="$HOME" XCODE_TOOLS=1 \
  XCODE_TOOLS_DIR="$work/x/Library/Developer/CommandLineTools" \
  "$gen" > "$work/gen.log" 2>&1)
end=$(date +%s.%N)
echo "extract $(echo "$extracted - $start" | bc) s," \
     "gen_sdk_package.sh $(echo "$end - $extracted" | bc) s," \
     "total $(echo "$end - $start" | bc) s"
