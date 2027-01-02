# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# liblzma of XZ Utils 5.8.5 as liblzma.5.
opt_fetch xz-5.8.5.tar.xz 753b33d20371fc0765e202763ef7771000b255fcb0b73951cf8c2baa86be47d2 \
  https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.xz \
  https://downloads.sourceforge.net/project/lzmautils/xz-5.8.5.tar.xz
opt_license xz "$OPT_SRC/COPYING" "$OPT_SRC/COPYING.0BSD"
LZ_B=$OPTB/lzma
opt_configure "$LZ_B" "$OPT_SRC" --disable-shared --enable-static --disable-xz --disable-xzdec --disable-lzmadec \
  --disable-lzmainfo --disable-lzma-links --disable-scripts --disable-doc --disable-nls --enable-threads=posix \
  >"$OPTB/lzma-configure.log"
opt_make "$LZ_B/src/liblzma" >"$OPTB/lzma-make.log"
opt_dylib liblzma.5.dylib 6.8 1 -force_load "$LZ_B/src/liblzma/.libs/liblzma.a"
opt_alias liblzma.5.dylib liblzma.dylib
