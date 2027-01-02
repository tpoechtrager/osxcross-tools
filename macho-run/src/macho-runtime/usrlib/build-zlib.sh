# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by build.sh unless ZLIB=0: build zlib as /usr/lib/libz.1.dylib. The sources are
# zlib 1.3.1 from the fossils of zlib.net, checked against its SHA-256.
# It uses the variables and functions of build.sh: O, CF, TMPDIR, par, wait_jobs, dylib_link, run, fetch_archive,
# install_dir.
step "zlib"
ZV=1.3.1
ZSUM=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
ZSRC=$TMPDIR/zlib-$ZV
if [ ! -f "$ZSRC/zlib.h" ]; then
  fetch_archive "$TMPDIR/zlib-$ZV.tar.gz" "$ZSUM" "https://zlib.net/fossils/zlib-$ZV.tar.gz" || {
    echo "build.sh: cannot fetch zlib-$ZV.tar.gz" >&2
    exit 1
  }
  ztmp=$(mktemp -d "$ZSRC.XXXXXX")
  tar -xzf "$TMPDIR/zlib-$ZV.tar.gz" -C "$ztmp" --strip-components=1
  install_dir "$ztmp" "$ZSRC" zlib.h
fi
mkdir -p "$O/zobj"
for f in adler32 compress crc32 deflate gzclose gzlib gzread gzwrite infback inffast inflate inftrees trees uncompr zutil; do
  par clang $CF -w -DHAVE_UNISTD_H -DHAVE_STDARG_H -I"$ZSRC" -c "$ZSRC/$f.c" -o "$O/zobj/$f.o"
done
wait_jobs
SDKROOT=$SDK run "$LD" -arch "$MACHO_RUN_ARCH" -dylib -install_name /usr/lib/libz.1.dylib -current_version 1.3.1 -compatibility_version 1.0.0 \
  $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" "$O"/zobj/*.o "$O/libhelpers.a" -lSystem -o "$O/libz.1.dylib" 2>&1 | grep -v "directory not found for option '-F" || true
[ -f "$O/libz.1.dylib" ] || {
  echo "build.sh: cannot link libz.1.dylib" >&2
  exit 1
}
