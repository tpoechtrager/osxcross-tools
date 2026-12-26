#!/usr/bin/env bash
# A 32-bit macho-run uses files of more than 4 GiB and times after 2038 (tests/large-files.c). Run on x86_64 Linux:
# tests/large-files.sh. It builds an i386 loader into build/loader-i386/ (next to build/native-runner/ of make
# native) with the Clang of the tests, 32-bit C++ libraries and the Unicorn source in tmp/. LARGE_LOADER is a 32-bit
# loader to test instead (a relative path is relative to the macho-run directory). The i386 program runs natively and
# checks the file. The arm64 program runs in Unicorn and also checks the times, which a 32-bit program cannot
# hold.
export MACHO_RUN_ARCH=i386 MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../env.sh" || exit
OUT=$TMPDIR/large-files; mkdir -p "$OUT"
skip() { echo "large-files: skipped, $1"; exit 0; }
[ "$(uname -s)-$(uname -m)" = Linux-x86_64 ] || skip "not an x86_64 Linux host"
[ -d "$SDK" ] && [ -f "$RT/libsystem" ] || skip "no i386 SDK or runtime"

L=${LARGE_LOADER:-}
if [ -n "$L" ]; then
  case $L in /*) ;; *) L=$B/$L ;; esac
else
  printf '#!/bin/sh\nexec "%s" -m32 "$@"\n' "$CLANG_DIR/clang" >"$OUT/cc32"
  printf '#!/bin/sh\nexec "%s" -m32 "$@"\n' "$CLANG_DIR/clang++" >"$OUT/cxx32"
  chmod +x "$OUT/cc32" "$OUT/cxx32"
  echo '#include <string>
int main() { return (int)std::string().size(); }' | "$OUT/cxx32" -x c++ - -o "$OUT/probe" -latomic 2>/dev/null ||
    skip "no 32-bit C++ libraries"
  [ -f "$TMPDIR/unicorn-src/CMakeLists.txt" ] || skip "no Unicorn source in tmp/ (make loader UNICORN_SYSTEM=0)"
  make -C "$B/src/loader" -j"$(nproc)" CXX="$OUT/cxx32" UC_CC="$OUT/cc32" UC_PROCESSOR=i386 UNICORN_SYSTEM=0 \
    OUT="$B/build/loader-i386" UC_BUILD="$OUT/unicorn" >"$OUT/loader.log" 2>&1 ||
    { echo "large-files: cannot build the 32-bit loader, see $OUT/loader.log"; exit 1; }
  L=$B/build/loader-i386/macho-run
fi

fail=0
run() { # DESCRIPTION OPTION PROGRAM
  if "$L" "$2" --clean-env "$3" "$OUT/file"; then echo "ok   $1"; else echo "FAIL $1"; fail=$((fail + 1)); fi
}
build() { # PROGRAM, for MACHO_RUN_ARCH
  "$B/tests/clang-ref" -O2 -Wall -c "$B/tests/large-files.c" -o "$1.o" && "$B/tests/link-static" -o "$1" "$1.o" ||
    { echo "large-files: cannot build $1"; exit 1; }
}

trap 'rm -f "$OUT/file"' EXIT
rm -f "$OUT/file"
truncate -s 5G "$OUT/file" || skip "no file of 5 GiB in $OUT"
[ "$(du -k "$OUT/file" | cut -f1)" -lt 10000 ] || skip "no sparse files in $OUT"
printf end | dd of="$OUT/file" bs=1 seek=$((5 * 1024 * 1024 * 1024 - 3)) conv=notrunc 2>/dev/null
touch -d '2045-01-01 00:00 UTC' "$OUT/file"

MACHO_RUN_LDFLAGS="-pagezero_size 0x10000" build "$OUT/i386"
run "i386, native: a file of 5 GiB" --native "$OUT/i386"
# env.sh of another architecture, in a shell of its own.
if (
  unset MACHO_RUN_VERSION_MIN
  export MACHO_RUN_ARCH=arm64
  . "$B/env.sh" && [ -d "$SDK" ] && [ -f "$RT/libsystem" ] && build "$OUT/arm64"
); then
  run "arm64, Unicorn: a file of 5 GiB and a time in 2045" --unicorn "$OUT/arm64"
else
  echo "large-files: arm64 skipped, no SDK or runtime"
fi

echo "large-files: $fail failed"
[ $fail = 0 ]
