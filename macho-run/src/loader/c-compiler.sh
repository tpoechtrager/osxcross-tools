#!/bin/sh
# Prints the C compiler that belongs to a C++ compiler: clang for clang++ and gcc for g++, with the same
# directory, prefix and version suffix. Unicorn and dynarmic have C files, and without this CMake builds
# them with the cc of the system, which can be another compiler. Prints nothing for another name or if there
# is no such program; CMake then chooses.
#   c-compiler.sh <C++ compiler>
dir= name=$1 suffix=
case $name in */*) dir=${name%/*}/ name=${name##*/};; esac
version=${name##*-}
case $name in
  *-*) case $version in '' | *[!0-9.]*) ;; *) suffix=-$version name=${name%-*};; esac;;
esac
case $name in
  *clang++) cc=$dir${name%clang++}clang$suffix;;
  *g++) cc=$dir${name%g++}gcc$suffix;;
  *) exit 0;;
esac
command -v "$cc" >/dev/null 2>&1 && printf '%s\n' "$cc"
exit 0
