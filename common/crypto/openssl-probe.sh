#!/bin/sh
#
# Checks that the OpenSSL backend (crypto/openssl/) works with the
# OpenSSL or LibreSSL that the flags point to. Used by crypto.mk, which
# passes its variables in the environment:
#
#   CS_ROOT      the root of the repository
#   CS_OBJ       the object directory; the files go to $CS_OBJ/openssl-probe/
#   CS_CXX, CS_CXXFLAGS, CS_LDFLAGS
#                the compiler and the flags of the build
#   CS_CFLAGS, CS_LIBS
#                OPENSSL_CFLAGS and OPENSSL_LIBS
#
# It compiles openssl.cpp itself, links it with crypto/openssl/probe.cpp
# and runs the program, so that a library that has the headers but not the
# API (LibreSSL's libcrypto.pc reports its own version, 3.x or 4.x), a
# library that does not link, and one that gives wrong answers are all
# found before the real build starts. Running the program matters on macOS,
# too: /usr/lib/libcrypto.dylib is LibreSSL without headers, and a program
# that is linked with it aborts at load ("Invalid dylib load").
#
# It prints one line and always exits with 0: "1 <library version>" if the
# backend works, "0 <reason>" if not. The result is kept in the object
# directory and used again while the compiler, the flags, the version of
# libcrypto and the sources of the probe do not change.

set -f

# The compiler, the flags and the libraries are shell text, as in the recipes of
# make, which may have quotes: eval reads them as the build does.

dir=$CS_OBJ/openssl-probe
result=$dir/result
log=$dir/log
# For the messages.
shownLog=${log#"$CS_ROOT"/}
# The version of the headers that the compiler finds, so that an update of
# the library runs the probe again also on systems without pkg-config.
version=$(printf '#include <openssl/opensslv.h>\nOPENSSL_VERSION_TEXT\n' |
  eval "$CS_CXX $CS_CFLAGS $CS_CXXFLAGS -E -x c++ -" 2>/dev/null | tail -n 1)
key="$CS_CXX|$CS_CXXFLAGS|$CS_LDFLAGS|$CS_CFLAGS|$CS_LIBS|$version"
sources="$CS_ROOT/common/crypto/openssl/probe.cpp
$CS_ROOT/common/crypto/openssl/openssl.cpp
$CS_ROOT/common/crypto/crypto.cpp
$CS_ROOT/common/crypto/crypto.h"

if [ -f "$result" ] && [ "$(sed -n 1p "$result")" = "$key" ]; then
  fresh=1
  for source in $sources; do
    [ "$source" -nt "$result" ] && fresh=
  done

  if [ -n "$fresh" ]; then
    sed 1d "$result"
    exit 0
  fi
fi

# crypto.mk reads stdout; stderr reaches the terminal at once, before the
# probe takes a second or two.
echo "crypto: checking the OpenSSL backend ..." 1>&2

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

for name in crypto/crypto crypto/openssl/openssl crypto/openssl/probe; do
  object=$dir/$(basename "$name").o
  objects="$objects $object"
  echo "$CS_CXX -c $name.cpp" >> "$log"

  eval "$CS_CXX -std=c++11 -I\"\$CS_ROOT\" -DOSXCROSS_TOOLS_CRYPTO_OPENSSL=1 \
    -DOSXCROSS_TOOLS_DEFAULT_CRYPTO='\"openssl\"' $CS_CFLAGS $CS_CXXFLAGS \
    -c -o \"\$object\" \"\$CS_ROOT/common/\$name.cpp\"" >> "$log" 2>&1 ||
    finish "0 openssl.cpp does not build with these OPENSSL_CFLAGS (see $shownLog)"
done

echo "$CS_CXX -o probe" >> "$log"

eval "$CS_CXX $CS_CXXFLAGS $CS_LDFLAGS -o \"\$dir/probe\" $objects $CS_LIBS" \
  >> "$log" 2>&1 ||
  finish "0 cannot link with these OPENSSL_LIBS (see $shownLog)"

echo "$dir/probe" >> "$log"
output=$("$dir/probe" 2>> "$log") ||
  finish "0 the OpenSSL self-test failed: ${output:-the program does not run} (see $shownLog)"

finish "1 $output"
