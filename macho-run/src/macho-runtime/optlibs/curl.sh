# libcurl 8.24.0 as libcurl.4 with TLS from LibreSSL, without the other optional libraries of curl but zlib. LibreSSL
# is linked into libcurl and exports nothing, so it does not clash with an OpenSSL of the program.
opt_fetch libressl-4.4.1.tar.gz 290cdf1b53c086255dc302f118b98602a444e9ae6d11e9bfdd8c9b1b60aa3a22 \
  https://ftp.openbsd.org/pub/OpenBSD/LibreSSL/libressl-4.4.1.tar.gz
opt_license libressl "$OPT_SRC/COPYING"
SSL_B=$OPTB/libressl
SSL_P=$OPTB/libressl-prefix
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
opt_fetch curl-8.24.0.tar.xz fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174 \
  https://curl.se/download/curl-8.24.0.tar.xz
opt_license curl "$OPT_SRC/COPYING"
CURL_B=$OPTB/curl
# Without the call of SCDynamicStoreCopyProxies on macOS: it only prepares NAT64, and SystemConfiguration and
# CoreFoundation would be needed for it.
CURL_SRC=$OPTB/curl-src
cp -r "$OPT_SRC" "$CURL_SRC"
python3 -I - "$CURL_SRC/lib/curl_setup.h" <<'PY'
import sys
p = sys.argv[1]
t = open(p).read()
old = "#    define CURL_MACOS_CALL_COPYPROXIES 1\n"
assert t.count(old) == 1
open(p, "w").write(t.replace(old, ""))
PY
# The CA certificates are looked up at run time (curl-ca.c).
python3 -I - "$CURL_SRC/lib/vtls/vtls_config.c" <<'PY'
import sys
p = sys.argv[1]
t = open(p).read()
# Defaults only when the program chose no CA certificates of its own.
parts = t.split("#ifdef CURL_CA_BUNDLE\n    if(")
assert len(parts) == 3
t = parts[0]
for suffix, part in zip(("", "_PROXY"), parts[1:]):
    t += "    if(!sslc->custom_capath && !sslc->custom_cafile && !sslc->custom_cablob) {\n"
    for kind, what in (("PATH", "path"), ("FILE", "file")):
        t += ("      const char *emu_curl_ca_%s(void);\n" % what)
    for kind, what in (("PATH", "path"), ("FILE", "file")):
        t += ("      if(!CURL_EASY_STR(data, STRING_SSL_CA%s%s) &&\n"
              "         Curl_setstropt(data, STRING_SSL_CA%s%s, emu_curl_ca_%s()))\n"
              "        return CURLE_OUT_OF_MEMORY;\n") % (kind, suffix, kind, suffix, what)
    t += "    }\n#ifdef CURL_CA_BUNDLE\n    if(" + part
open(p, "w").write(t)
PY
"$CLANG_DIR/clang" $CF -O2 -Wall -Werror -c "$OPTD/curl-ca.c" -o "$OPTB/curl-ca.o"
CURL_Z=--without-zlib
[ "${ZLIB:-1}" != 1 ] || CURL_Z=--with-zlib
opt_configure "$CURL_B" "$CURL_SRC" --disable-shared --enable-static --with-openssl="$SSL_P/usr" \
  --without-ca-bundle --without-ca-path --without-ca-fallback --without-libpsl --without-brotli \
  --without-zstd --without-libidn2 --without-nghttp2 --without-libssh2 --disable-ldap --disable-ldaps \
  --disable-manual --disable-docs --disable-symbol-hiding "$CURL_Z" CPPFLAGS="-I$ZSRC" LDFLAGS="-L$O" >"$OPTB/curl-configure.log"
# __builtin_available needs __isPlatformVersionAtLeast of compiler-rt, which there is not for every architecture. The
# runtime has the functions that curl asks for with it.
grep -v '^#define HAVE_BUILTIN_AVAILABLE ' "$CURL_B/lib/curl_config.h" >"$OPTB/curl_config.h"
cp "$OPTB/curl_config.h" "$CURL_B/lib/curl_config.h"
opt_make "$CURL_B/lib" >"$OPTB/curl-make.log"
CURL_ZLIB=
[ "${ZLIB:-1}" != 1 ] || CURL_ZLIB=$O/libz.1.dylib
opt_dylib libcurl.4.dylib 9 7 -force_load "$CURL_B/lib/.libs/libcurl.a" "$OPTB/curl-ca.o" \
  "$SSL_P/usr/lib/libssl.a" "$SSL_P/usr/lib/libcrypto.a" $CURL_ZLIB -exported_symbol '_curl_*'
opt_alias libcurl.4.dylib libcurl.dylib
