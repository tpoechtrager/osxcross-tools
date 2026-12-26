#!/bin/sh
#
# Checks that a TLS backend works with a library: it compiles the backend with
# the command of the build, links it with probe/probe.cpp and runs the program,
# which makes connections in memory. Run by tls-choose.sh, which has the
# variables.
#
# Usage: tls-check.sh openssl|system|own
#          openssl  OpenSSL or LibreSSL, as for the crypto library
#          system   an installed Mbed TLS
#          own      our own build of Mbed TLS, which is downloaded and built
#                   first
#
# Prints one line and exits with 0: "1 <library version>" if the backend works,
# "0 <reason>" if not. As in openssl-probe.sh, only the objects are kept, in
# <TLS_DIR>/<kind>/. The file libs there has the flags for the linker.

set -f

kind=$1
common=$TLS_ROOT/common
thirdParty=$common/formats/third_party
dir=$TLS_DIR/$kind
log=$dir/log
# For the messages.
shownLog=${log#"$TLS_ROOT"/}

finish() {
  printf '%s\n' "$1"
  exit 0
}

mkdir -p "$dir" 2>/dev/null && : 2>/dev/null > "$log" ||
  finish "0 cannot write to $dir"

case $kind in
openssl) backend=openssl library=OpenSSL ;;
*) backend=mbedtls library="Mbed TLS" ;;
esac

# targetFlags <flag>...: those of the flags that the C files need, too, because
# they choose the architecture or the system.
targetFlags() {
  take=

  for flag in "$@"; do
    if [ -n "$take" ]; then
      printf '%s ' "$flag"
      take=
    else
      case $flag in
      -arch | -target | -isysroot | --sysroot)
        printf '%s ' "$flag"
        take=1
        ;;
      -m* | -isysroot* | --sysroot=* | --target=* | -B* | -f[pP][iI][cCeE])
        printf '%s ' "$flag"
        ;;
      esac
    fi
  done
}

# buildOwn: downloads and builds Mbed TLS.
buildOwn() {
  if [ -f "$TLS_SOURCE/include/mbedtls/build_info.h" ]; then
    source=$TLS_SOURCE
  else
    source=$TLS_OBJ/mbedtls-src
    sh "$common/lock.sh" "$source.lock" \
      sh "$common/tls/fetch-mbedtls.sh" "$source" "$dir"
    status=$?

    if [ $status != 0 ]; then
      grep -q '^mbedtls: SHA-256 of ' "$dir/fetch.log" &&
        finish "0 the archive of Mbed TLS has a wrong checksum and is not used"
      finish "0 Mbed TLS cannot be downloaded"
    fi
  fi

  # shellcheck disable=SC2086
  cc="$TLS_CC $TLS_MBEDTLS_CFLAGS $(targetFlags $TLS_CXX $TLS_LDFLAGS)"
  # The versions: an update may replace a compiler under the same path.
  # shellcheck disable=SC2086
  key=$( { printf '%s' "$cc|$TLS_CXX_ID|$source|"
           LC_ALL=C $TLS_CC --version
           cat "$source/.fetched"; } 2>/dev/null | cksum | tr ' ' -)
  built=$TLS_OBJ/$TLS_TARGET/mbedtls-$key
  mkdir -p "$built" || finish "0 cannot write to $built"
  [ -f "$built/libmbedtls.a" ] ||
    echo "tls: building Mbed TLS from source ..." 1>&2
  jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)
  [ "$jobs" -le 8 ] || jobs=8
  MBEDTLS_SRC=$source MBEDTLS_OBJ=$built MBEDTLS_CC=$cc \
    AR=${TLS_AR:-$(sh "$common/find-ar.sh" "$TLS_CXX")} \
    TMPDIR=$dir MAKEFLAGS='' sh "$common/lock.sh" "$built.lock" \
    "$TLS_MAKE" --no-print-directory -j"$jobs" \
    -f "$thirdParty/mbedtls/mbedtls.mk" >> "$log" 2>&1 ||
    finish "0 Mbed TLS cannot be built (see $shownLog)"

  config=$thirdParty/mbedtls
  cflags="-I'$source/include' -I'$source/tf-psa-crypto/include' \
-I'$source/tf-psa-crypto/drivers/builtin/include' \
-DMBEDTLS_CONFIG_FILE='\"$config/mbedtls-config.h\"' \
-DTF_PSA_CRYPTO_CONFIG_FILE='\"$config/crypto-config.h\"'"
  libs="'$built/libmbedtls.a'"
}

case $kind in
openssl)
  cflags=$TLS_OPENSSL_CFLAGS
  libs=$TLS_OPENSSL_LIBS
  headers='#include <openssl/opensslv.h>
#if !defined(LIBRESSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER < 0x30000000L
cs_too_old
#else
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif
OPENSSL_VERSION_TEXT'
  oldest=3.0
  ;;
*)
  if [ "$kind" = system ]; then
    cflags=$TLS_SYSTEM_CFLAGS
    libs=$TLS_SYSTEM_LIBS
  else
    buildOwn
  fi

  headers='#include <mbedtls/version.h>
#if MBEDTLS_VERSION_NUMBER < 0x03060000
cs_too_old
#else
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#endif
MBEDTLS_VERSION_STRING'
  oldest=3.6
  ;;
esac

# Under another name first: another build may read it.
printf '%s\n' "$libs" > "$dir/libs.tmp" && mv "$dir/libs.tmp" "$dir/libs"

# As in openssl-probe.sh: headers that change without a newer time.
text=$(printf '%s\n' "$headers" |
  eval "sh '$common/preprocess.sh' $TLS_CXX $TLS_FLAGS $cflags" 2>> "$log") ||
  finish "0 no headers of $library"
version=$(printf '%s\n' "$text" | sed -n '$s/"//gp')
# The text of OpenSSL and LibreSSL has the name.
[ $backend = openssl ] || version="$library $version"

case $text in
*cs_too_old*) finish "0 $version is older than $oldest" ;;
esac

identity="$version $cflags $(printf '%s\n' "$text" | cksum)"
libraryObjects="tls/$backend/$backend.o tls/$backend/probe.o"
objects="tls/transport.o $libraryObjects tls/probe/probe.o \
base/platform/$TLS_PLATFORM/server-chain.o"

if [ "$(cat "$dir/headers" 2>/dev/null)" != "$identity" ]; then
  rm -f "$dir/tls/$backend/$backend.o" "$dir/tls/$backend/probe.o"
  printf '%s\n' "$identity" > "$dir/headers"
fi

[ -f "$dir/tls/$backend/$backend.o" ] ||
  echo "tls: checking $version ..." 1>&2

CS_ROOT=$TLS_ROOT CS_DIR=$dir CS_CXX=$TLS_CXX CS_FLAGS=$TLS_FLAGS \
  CS_CFLAGS=$cflags CS_OBJS=$objects CS_LIBRARY_OBJS=$libraryObjects \
  TMPDIR=$dir MAKEFLAGS='' "$TLS_MAKE" --no-print-directory -j4 \
  -f "$common/probe-objects.mk" >> "$log" 2>&1 ||
  finish "0 $backend.cpp does not build with $version (see $shownLog)"

# With the crypto backend, which the tools use in the same program.
paths=
for object in $objects; do paths="$paths '$dir/$object'"; done
[ "$kind" != openssl ] || paths="$paths $TLS_CRYPTO_OBJS"

link="$TLS_CXX $TLS_LDFLAGS -o '$dir/probe' $paths $libs $TLS_PLATFORM_LIBS"
echo "$link" >> "$log"
eval "$link" >> "$log" 2>&1 ||
  finish "0 cannot link with $version (see $shownLog)"

echo "$dir/probe" >> "$log"

if output=$(ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0" \
    "$dir/probe" 2>> "$log"); then
  finish "1 $output"
fi

if [ "$kind" != openssl ] && [ -z "$output" ]; then
  # In a cross build, no program runs. Mbed TLS was linked, which has to do.
  echo 'int main() { return 0; }' > "$dir/empty.cpp"
  eval "$TLS_CXX $TLS_LDFLAGS -o '$dir/empty' '$dir/empty.cpp' \
    $TLS_PLATFORM_LIBS" >> "$log" 2>&1

  "$dir/empty" 2>> "$log" || finish "1 $version"
fi

finish "0 the test of $version failed: ${output:-the program does not run} (see $shownLog)"
