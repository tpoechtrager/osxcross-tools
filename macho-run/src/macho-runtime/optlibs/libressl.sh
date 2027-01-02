# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by curl.sh and security.sh: LibreSSL, which both link statically and do not export. It is built once per
# runtime. Sets SSL_P, the directory with its usr/include and usr/lib/lib{crypto,ssl}.a.
opt_fetch libressl-4.4.1.tar.gz 290cdf1b53c086255dc302f118b98602a444e9ae6d11e9bfdd8c9b1b60aa3a22 \
  https://ftp.openbsd.org/pub/OpenBSD/LibreSSL/libressl-4.4.1.tar.gz
opt_license libressl "$OPT_SRC/COPYING"
SSL_B=$OPTB/libressl
SSL_P=$OPTB/libressl-prefix
if [ ! -f "$SSL_P/complete" ]; then
  rm -rf "$SSL_B" "$SSL_P" # of a build that failed
  # The directory of openssl.cnf does not exist: the configuration of the host's OpenSSL has settings that LibreSSL
  # rejects, and the CA certificates are looked up by curl-ca.c.
  opt_configure "$SSL_B" "$OPT_SRC" --disable-shared --enable-static --with-openssldir=/var/empty/ssl >"$OPTB/ssl-configure.log"
  opt_make "$SSL_B/crypto" >"$OPTB/ssl-make.log"
  opt_make "$SSL_B/ssl" >>"$OPTB/ssl-make.log"
  make -C "$SSL_B/include" install DESTDIR="$SSL_P" >>"$OPTB/ssl-make.log"
  mkdir -p "$SSL_P/usr/lib"
  cp "$SSL_B/crypto/.libs/libcrypto.a" "$SSL_B/ssl/.libs/libssl.a" "$SSL_P/usr/lib"
  # For targets without getentropy, LibreSSL builds its own generator. The one of the runtime, which takes the host's
  # random numbers, is used everywhere instead.
  for a in "$SSL_P/usr/lib/libcrypto.a" "$SSL_P/usr/lib/libssl.a"; do
    for m in $("$CLANG_DIR/llvm-ar" t "$a" | grep -E '(arc4random|getentropy_[a-z]*)\.o$' | grep -v arc4random_uniform); do
      "$CLANG_DIR/llvm-ar" d "$a" "$m"
    done
  done
  "$CLANG_DIR/clang" $CF -O2 -Wall -Werror -c "$OPTD/libressl-rng.c" -o "$OPTB/libressl-rng.o"
  "$CLANG_DIR/llvm-ar" r "$SSL_P/usr/lib/libcrypto.a" "$OPTB/libressl-rng.o"
  : >"$SSL_P/complete"
fi
