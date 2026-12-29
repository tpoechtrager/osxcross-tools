#!/bin/sh
#
# Checks that the liblzma, libdeflate or libbz2 of the system can be used
# instead of the pinned version that third_party/<library>/ builds. Used by
# system-lib.mk, which passes its variables in the environment:
#
#   XG_LIB       xz, libdeflate, bzip2 or lzfse
#   XG_ROOT      common/formats/ (with compress/ and third_party/)
#   XG_OBJ       the object directory; the files go to
#                $XG_OBJ/system-probe/$XG_LIB/
#   XG_CXX, XG_CXXFLAGS, XG_LDFLAGS
#                the compiler and the flags of the build
#   XG_CFLAGS, XG_LIBS
#                the compiler flags and libraries for the system library
#
# It compiles the sources of the tool that call the library
# (compress/xz.cpp, gzip.cpp, zlib.cpp, lzfse.cpp and lzvn.cpp) with the flags
# of the build, links them with third_party/<library>/probe.cpp and runs the
# program, so that a library without its header, a library that does not link or does
# not run (such as one for another target), a header that does not match the
# library, and a library that gives other answers than the pinned version
# are all found before the real build starts. The probe decodes fixed data
# and, for liblzma and libdeflate, compresses a fixed buffer at each level of
# the tool and compares the digests with those of the pinned version: the
# tarballs must be the same on every machine.
#
# It prints one line and always exits with 0: "1 <library version>" if the
# library can be used, "0 <reason>" if not. The result is kept in the object
# directory and used again while the compiler, the flags, the header of the
# library and the sources of the probe do not change.

set -f

# The compiler, the flags and the libraries are shell text, as in the recipes of
# make, which may have quotes: eval reads them as the build does.

dir=$XG_OBJ/system-probe/$XG_LIB
result=$dir/result
log=$dir/log
root=$XG_ROOT
third=$root/third_party
repo=$root/../..
common=$root/..

case $XG_LIB in
  xz)
    header=lzma.h
    sources="$root/compress/xz.cpp $common/crypto/builtin/sha.cpp"
    ;;
  libdeflate)
    header=libdeflate.h
    sources="$root/compress/gzip.cpp $root/compress/zlib.cpp
$common/crypto/builtin/sha.cpp"
    ;;
  bzip2)
    header=bzlib.h
    sources=
    ;;
  lzfse)
    header=lzfse.h
    sources="$root/compress/lzfse.cpp $root/compress/lzvn.cpp"
    ;;
  *)
    printf '0 unknown library %s\n' "$XG_LIB"
    exit 0
    ;;
esac

probe=$third/$XG_LIB/probe.cpp
flags="$XG_CFLAGS $XG_CXXFLAGS"
# compress/lzfse.cpp is built for the library only with this define.
[ "$XG_LIB" != lzfse ] || flags="$flags -DOSXCROSS_TOOLS_LZFSE=1"

# The text of the header after the preprocessor, so that an update of the
# library runs the probe again, also on systems without pkg-config.
headerKey=$(printf '#include <%s>\n' "$header" |
  eval "$XG_CXX $flags -E -x c++ -" 2>/dev/null | cksum)
key="$XG_CXX|$XG_CXXFLAGS|$XG_LDFLAGS|$XG_CFLAGS|$XG_LIBS|$headerKey"
watched="$probe $sources $third/probe-data.h $third/system-probe.sh
$common/crypto/builtin/sha.h $root/compress/xz.h $root/compress/gzip.h
$root/compress/zlib.h $root/compress/lzfse.h $root/compress/lzvn.h"

if [ -f "$result" ] && [ "$(sed -n 1p "$result")" = "$key" ]; then
  fresh=1
  for source in $watched; do
    [ "$source" -nt "$result" ] && fresh=
  done

  if [ -n "$fresh" ]; then
    sed 1d "$result"
    exit 0
  fi
fi

# make reads stdout; stderr reaches the terminal at once, before the probe
# takes a second or two.
echo "$XG_LIB: checking the system library ..." 1>&2

# The result is written last, so that an interrupted probe runs again.
finish() {
  printf '%s\n%s\n' "$key" "$1" > "$result" 2>/dev/null
  printf '%s\n' "$1"
  exit 0
}

mkdir -p "$dir" 2>/dev/null || {
  printf '0 cannot create %s\n' "$dir"
  exit 0
}
rm -f "$result"
: > "$log"
objects=

for source in $probe $sources; do
  object=$dir/$(basename "$source" .cpp).o
  objects="$objects $object"
  echo "$XG_CXX -c $source" >> "$log"

  eval "$XG_CXX -std=c++11 -I\"\$repo\" $flags \
    -c -o \"\$object\" \"\$source\"" >> "$log" 2>&1 ||
    finish "0 cannot compile the test with these flags; is the header $header installed? (see $log)"
done

echo "$XG_CXX -o probe" >> "$log"

eval "$XG_CXX $XG_CXXFLAGS $XG_LDFLAGS -o \"\$dir/probe\" $objects $XG_LIBS" \
  >> "$log" 2>&1 ||
  finish "0 cannot link the test with these libraries: $XG_LIBS (see $log)"

echo "$dir/probe" >> "$log"
run=
command -v timeout >/dev/null 2>&1 && run="timeout 600"
# shellcheck disable=SC2086
output=$($run "$dir/probe" 2>> "$log") ||
  finish "0 the test fails: ${output:-the program does not run} (see $log)"

finish "1 $output"
