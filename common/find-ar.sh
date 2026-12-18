#!/bin/sh
# Prints the archiver that matches the C++ compiler given as $1: a prefixed
# GCC (x86_64-w64-mingw32-g++) has a prefixed ar, Clang uses the llvm-ar next
# to it or in PATH, else ar. Run by library-build.mk when AR is not set.

cxx=${1%% *}

case $cxx in
*-g++) ar=${cxx%g++}ar ;;
*-c++) ar=${cxx%c++}ar ;;
*clang++*)
  path=$(command -v "$cxx" 2>/dev/null)
  ar=llvm-ar
  [ -n "$path" ] && [ -x "${path%/*}/llvm-ar" ] && ar=${path%/*}/llvm-ar
  ;;
*) ar= ;;
esac

if [ -n "$ar" ] && command -v "$ar" >/dev/null 2>&1; then
  echo "$ar"
else
  echo ar
fi
