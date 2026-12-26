#!/bin/sh
#
# Chooses the TLS libraries of a build. Run by tls.mk, which passes these
# variables in the environment:
#
#   TLS_ROOT       the root of the repository
#   TLS_OBJ, TLS_TARGET
#                  common/obj and the directory in it for the target
#   TLS_DIR        where the objects of the tests go
#   TLS_MAKE, TLS_CXX, TLS_CXX_ID
#   TLS_AR         the archiver; empty: the one of the compiler
#   TLS_FLAGS      the flags of the objects of the library
#   TLS_LDFLAGS    the flags of the build for linking a program
#   TLS_PLATFORM, TLS_PLATFORM_LIBS
#   TLS_ENABLE_OPENSSL, TLS_ENABLE_MBEDTLS, TLS_SYSTEM_MBEDTLS
#                  auto, 1 or 0
#   TLS_OPENSSL_CFLAGS, TLS_OPENSSL_LIBS
#   TLS_CRYPTO_OBJS
#                  the objects of the crypto backend with OpenSSL, if it is
#                  used
#   TLS_SYSTEM_CFLAGS, TLS_SYSTEM_LIBS
#                  the flags of an installed Mbed TLS
#   TLS_CC, TLS_MBEDTLS_CFLAGS, TLS_SOURCE, TLS_DOWNLOAD
#                  for our own build of Mbed TLS
#   TLS_SECONDS, TLS_DOWNLOAD_SECONDS, TLS_BUILD_SECONDS
#                  the time limits
#
# Prints one line: the libraries, joined by '+' (openssl, system and own as in
# tls-check.sh, or none), a blank and the text for the user. Always exits with
# 0.

here=$TLS_ROOT/common/tls
libraries=
texts=
reasons=

# check <kind> <seconds>: 0 if it works. Sets result, the version or the reason.
check() {
  mkdir -p "$TLS_DIR" 2>/dev/null
  result=$(sh "$here/../time-limit.sh" "$2" "$TLS_DIR" \
    sh "$here/../lock.sh" "$TLS_DIR/$1.lock" sh "$here/tls-check.sh" "$1")
  status=$?
  # The text goes through make and into the program.
  result=$(printf '%s' "$result" | tr -c 'A-Za-z0-9 .,:=()/_+-' '?')

  case $status:$result in
  0:"1 "*)
    result=${result#1 }
    return 0
    ;;
  0:"0 "*) result=${result#0 } ;;
  124:*) result="the test took more than $2 seconds" ;;
  *) result="the test ended with status $status" ;;
  esac
  return 1
}

use() {
  libraries=$libraries${libraries:++}$1
  texts=$texts${texts:+, }$2
}

reject() { reasons=$reasons${reasons:+; }$1; }

case $TLS_ENABLE_OPENSSL in
0) reject "ENABLE_OPENSSL=0" ;;
1) use openssl "openssl (ENABLE_OPENSSL=1)" ;;
*)
  if check openssl "$TLS_SECONDS"; then
    use openssl "openssl ($result)"
  else
    reject "openssl: $result"
  fi
  ;;
esac

if [ "$TLS_ENABLE_MBEDTLS" = 0 ]; then
  reject "ENABLE_MBEDTLS=0"
elif [ "$TLS_ENABLE_MBEDTLS" = 1 ] || [ -z "$libraries" ]; then
  why=${libraries:+ENABLE_MBEDTLS=1}
  why=${why:-$reasons}
  found=

  if [ "$TLS_SYSTEM_MBEDTLS" != 0 ]; then
    if check system "$TLS_SECONDS"; then
      use system "mbedtls ($result of the system; $why)"
      found=1
    else
      reject "mbedtls of the system: $result"
    fi
  fi

  if [ -z "$found" ] && [ "$TLS_SYSTEM_MBEDTLS" != 1 ]; then
    if check own "$TLS_BUILD_SECONDS"; then
      use own "mbedtls ($result, built from source; $why)"
    else
      reject "mbedtls: $result"
    fi
  fi
fi

echo "${libraries:-none} ${texts:-$reasons}"
