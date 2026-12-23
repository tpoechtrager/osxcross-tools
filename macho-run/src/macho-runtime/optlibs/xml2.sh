# libxml2 2.13.9 (the last series with the ABI of libxml2.2) as libxml2.2, with the parts that the SDK's headers
# enable. Apple's builds use ICU for the other encodings; this one uses libiconv.2 (the iconv of the C library,
# or that of OPTLIBS=iconv).
opt_fetch libxml2-2.13.9.tar.xz a2c9ae7b770da34860050c309f903221c67830c86e4a7e760692b803df95143a \
  https://download.gnome.org/sources/libxml2/2.13/libxml2-2.13.9.tar.xz
opt_license libxml2 "$OPT_SRC/Copyright"
XML_B=$OPTB/libxml2
XML_Z=--without-zlib
[ "${ZLIB:-1}" != 1 ] || XML_Z=--with-zlib
opt_configure "$XML_B" "$OPT_SRC" --disable-shared --enable-static --without-python --without-lzma --without-icu \
  --with-iconv "$XML_Z" --with-threads --with-legacy --with-ftp --with-http --with-schematron --with-xptr-locs \
  --with-debug --with-modules CPPFLAGS="-I$ZSRC" LDFLAGS="-L$O" >"$OPTB/xml2-configure.log"
opt_make "$XML_B" libxml2.la >"$OPTB/xml2-make.log"
XML_ZLIB=
[ "${ZLIB:-1}" != 1 ] || XML_ZLIB=$O/libz.1.dylib
opt_dylib libxml2.2.dylib 10.9.0 10.0.0 -force_load "$XML_B/.libs/libxml2.a" $XML_ZLIB -liconv
opt_alias libxml2.2.dylib libxml2.dylib
