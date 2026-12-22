# libcurl 8.24.0 as libcurl.4, without TLS and without the other optional libraries but zlib.
opt_fetch curl-8.24.0.tar.xz fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174 \
  https://curl.se/download/curl-8.24.0.tar.xz
CURL_B=$OPTB/curl
# Without the call of SCDynamicStoreCopyProxies on macOS: it only prepares NAT64, and SystemConfiguration and
# CoreFoundation would be needed for it.
CURL_SRC=$OPTB/curl-src
cp -r "$OPT_SRC" "$CURL_SRC"
python3 - "$CURL_SRC/lib/curl_setup.h" <<'PY'
import sys
p = sys.argv[1]
t = open(p).read()
old = "#    define CURL_MACOS_CALL_COPYPROXIES 1\n"
assert t.count(old) == 1
open(p, "w").write(t.replace(old, ""))
PY
CURL_Z=--without-zlib
[ "${ZLIB:-1}" != 1 ] || CURL_Z=--with-zlib
opt_configure "$CURL_B" "$CURL_SRC" --disable-shared --enable-static --without-ssl --without-libpsl --without-brotli \
  --without-zstd --without-libidn2 --without-nghttp2 --without-libssh2 --disable-ldap --disable-ldaps \
  --disable-manual --disable-docs --disable-symbol-hiding "$CURL_Z" CPPFLAGS="-I$ZSRC" LDFLAGS="-L$O" >"$OPTB/curl-configure.log"
opt_make "$CURL_B/lib" >"$OPTB/curl-make.log"
CURL_ZLIB=
[ "${ZLIB:-1}" != 1 ] || CURL_ZLIB=$O/libz.1.dylib
opt_dylib libcurl.4.dylib 9 7 -force_load "$CURL_B/lib/.libs/libcurl.a" $CURL_ZLIB -exported_symbol '_curl_*'
opt_alias libcurl.4.dylib libcurl.dylib
