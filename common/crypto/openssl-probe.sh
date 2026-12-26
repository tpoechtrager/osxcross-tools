#!/bin/sh
#
# Checks that the OpenSSL backend (crypto/openssl/) works with the
# OpenSSL or LibreSSL that the flags point to. Used by openssl-flags.mk, which
# passes its variables in the environment:
#
#   CS_ROOT      the root of the repository
#   CS_DIR       where the files go
#   CS_MAKE      GNU make
#   CS_CXX, CS_FLAGS
#                the compiler and the flags of the objects of the library
#   CS_CFLAGS    OPENSSL_CFLAGS
#   CS_LDFLAGS   the flags of the build for linking a program
#   CS_LIBS      OPENSSL_LIBS and the libraries of the platform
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
# backend works, "0 <reason>" if not. Only the objects are kept: the program is
# linked and run in every build, because a library can change or disappear
# without its headers.

set -f

# The compiler, the flags and the libraries are shell text, as in the recipes of
# make, which may have quotes: eval reads them as the build does.

dir=$CS_DIR
log=$dir/log
# For the messages.
shownLog=${log#"$CS_ROOT"/}
object=$dir/crypto/openssl/openssl.o

finish() {
  printf '%s\n' "$1"
  exit 0
}

mkdir -p "$dir" 2>/dev/null && : 2>/dev/null > "$log" ||
  finish "0 cannot write to $dir"

# What the compiler makes of the headers. An update of the library may bring
# headers that are older than the objects, which make does not notice.
headers='#include <openssl/opensslv.h>
#if !defined(LIBRESSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER < 0x30000000L
cs_too_old
#else
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>
#endif
OPENSSL_VERSION_TEXT'
# Of a compiler for several architectures (-arch), each one prints them.
text=$(printf '%s\n' "$headers" |
  eval "$CS_CXX $CS_FLAGS $CS_CFLAGS -MF /dev/null -E -x c++ -" 2>> "$log") ||
  finish "0 no headers of OpenSSL"
version=$(printf '%s\n' "$text" | sed -n '$s/"//gp')

case $text in
*cs_too_old*) finish "0 $version is older than 3.0" ;;
esac

identity="$version $(printf '%s\n' "$text" | cksum)"

if [ "$(cat "$dir/headers" 2>/dev/null)" != "$identity" ]; then
  rm -f "$object"
  printf '%s\n' "$identity" > "$dir/headers"
fi

# make reads stdout; stderr reaches the terminal at once, before the probe
# takes a second or two.
[ -f "$object" ] || echo "crypto: checking the OpenSSL backend ..." 1>&2

# TMPDIR: a make and compilers that are ended at the time limit leave files.
CS_OBJS="crypto/crypto.o crypto/openssl/openssl.o crypto/openssl/probe.o" \
  CS_LIBRARY_OBJS=crypto/openssl/openssl.o TMPDIR="$dir" \
  MAKEFLAGS='' "$CS_MAKE" --no-print-directory -j3 \
  -f "$CS_ROOT/common/probe-objects.mk" >> "$log" 2>&1 ||
  finish "0 openssl.cpp does not build with $version (see $shownLog)"

echo "$CS_CXX $CS_LDFLAGS -o probe ... $CS_LIBS" >> "$log"

eval "$CS_CXX $CS_LDFLAGS -o \"\$dir/probe\" \"\$dir/crypto/crypto.o\" \
  \"\$object\" \"\$dir/crypto/openssl/probe.o\" $CS_LIBS" >> "$log" 2>&1 ||
  finish "0 cannot link with these OPENSSL_LIBS (see $shownLog)"

echo "$dir/probe" >> "$log"
# With the sanitizers of the tests: a leak in the library is not a reason to do
# without it.
output=$(ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0" \
  "$dir/probe" 2>> "$log") ||
  finish "0 the OpenSSL self-test failed: ${output:-the program does not run} (see $shownLog)"

finish "1 $output"
