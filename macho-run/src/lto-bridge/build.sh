#!/usr/bin/env bash
# Build the libLTO bridge into build/lto-bridge/: libLTO.dylib (Mach-O, x86_64 and arm64) and lto-helper (a program of
# this machine), which belong into one directory. Needs a macOS SDK, as the runtimes do. LTO_ARCHS="x86_64" builds fewer
# architectures, LTO_OUT is another output directory, CXX is the compiler of the helper (default clang++).
set -e
D=$(cd "$(dirname "$0")" && pwd)
OUT=${LTO_OUT:-$D/../../build/lto-bridge}
mkdir -p "$OUT"
T=$(mktemp -d)
trap 'rm -rf "${T:?}"' EXIT

echo "$OUT/lto-helper"
"${CXX:-clang++}" -std=c++14 -O2 -Wall -Wextra "$D/helper.cpp" -o "$T/lto-helper" -ldl -lpthread

slices=()
for a in ${LTO_ARCHS:-x86_64 arm64}; do
  (
    export MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=macos
    . "$D/../../env.sh"
    [ -d "$SDK" ] || { echo "lto-bridge: no macOS SDK ($SDK)" >&2; exit 1; }
    [ -x "$LD" ] || ld64_build
    "$CLANG_DIR/clang" -target "$a-apple-macos11" -isysroot "$SDK" -std=gnu11 -O2 -Wall -Wextra -fvisibility=hidden \
      -c "$D/bridge.c" -o "$T/$a.o"
    "$LD" -arch "$a" -dylib -macosx_version_min 11.0 -syslibroot "$SDK" -install_name @rpath/libLTO.dylib \
      -current_version 1 -compatibility_version 1 "$T/$a.o" -lSystem -o "$T/$a.dylib"
  )
  slices+=("$T/$a.dylib")
done
echo "$OUT/libLTO.dylib"
( . "$D/../../env.sh" && "$LIPO" -create "${slices[@]}" -output "$T/libLTO.dylib" )
# A new file, not new contents: a linker that runs may have the old one mapped.
mv -f "$T/lto-helper" "$T/libLTO.dylib" "$OUT/"
