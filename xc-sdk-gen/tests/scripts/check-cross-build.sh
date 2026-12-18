#!/usr/bin/env bash
#
# Checks that builds with different compilers in one tree do not mix their
# objects: the Makefile keeps the objects of each target of the compiler in
# obj/<target>/. It copies the tool and common/ to a temporary directory,
# builds with the default compiler, then with the MinGW compiler (if there
# is one), then with the default one again, and checks that every build links
# and makes a program of its own kind (ELF or Mach-O, and PE for MinGW).
#
# Usage: check-cross-build.sh [<MinGW C++ compiler>]
#        (default: x86_64-w64-mingw32-g++)

set -e

here=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
mingw=${1:-x86_64-w64-mingw32-g++}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

if ! command -v "$mingw" >/dev/null 2>&1; then
  echo "check-cross-build.sh: no $mingw, nothing to check"
  exit 0
fi

mkdir "$work/xc-sdk-gen"
(cd "$here" && tar -c --exclude='./obj' --exclude='./tests/obj' \
  --exclude='./fuzz/obj' --exclude='./imgtool/obj' --exclude='*.tar.xz' \
  --exclude='./xc-sdk-gen' --exclude='./xc-sdk-gen.exe' .) |
  (cd "$work/xc-sdk-gen" && tar -x)
cp -r "$here/../common" "$work/common"
cp -r "$here/../test-framework" "$work/test-framework"

cd "$work/xc-sdk-gen"
make V=0 -j8 >/dev/null
[ "$(head -c 4 xc-sdk-gen | od -An -tx1 | tr -d ' ')" != "4d5a9000" ]
native=$(head -c 2 xc-sdk-gen | od -An -c | tr -d ' ')
make V=0 -j8 CXX="$mingw" >/dev/null
[ "$(head -c 2 xc-sdk-gen.exe)" = "MZ" ]
# And back: the objects of the first build are still there and still good.
rm -f xc-sdk-gen
make V=0 -j8 >/dev/null
[ "$(head -c 2 xc-sdk-gen | od -An -c | tr -d ' ')" = "$native" ]
ls obj | grep -q mingw
echo "check-cross-build.sh: ok ($(ls obj | grep -v xz-src | tr '\n' ' '))"
