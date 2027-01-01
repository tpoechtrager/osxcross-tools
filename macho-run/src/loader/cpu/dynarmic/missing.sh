#!/bin/sh
# Prints what the build of dynarmic lacks, nothing when all is there: missing.sh <C++ compiler>...
# Clang before 18 cannot compile the pinned commit of dynarmic.
missing=
need() { missing="${missing:+$missing and }$1"; }
command -v git >/dev/null 2>&1 || need Git
command -v cmake >/dev/null 2>&1 || need CMake
printf '%s\n' '#include <bit>' '#include <concepts>' '#if defined(__clang__) && __clang_major__ < 18' '#error' '#endif' \
  'int main() { return std::popcount(1u) - 1; }' |
  "$@" -std=c++20 -mcx16 -fsyntax-only -x c++ - >/dev/null 2>&1 ||
  need "Clang 18 or later, or a GCC with C++20 (CXX is $*)"
[ -z "$missing" ] || echo "$missing"
