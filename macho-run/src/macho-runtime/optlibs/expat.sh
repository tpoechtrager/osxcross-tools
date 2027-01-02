# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Expat 2.11.0 as libexpat.1.
opt_fetch expat-2.11.0.tar.xz 61e7614b602201c28a189dafee78f5bceaee192bbde46a930752ff09cf5542fa \
  https://github.com/libexpat/libexpat/releases/download/R_2_11_0/expat-2.11.0.tar.xz
opt_license expat "$OPT_SRC/COPYING"
EX_B=$OPTB/expat
opt_configure "$EX_B" "$OPT_SRC" --disable-shared --enable-static --without-docbook --without-examples \
  --without-tests --without-xmlwf CPPFLAGS=-DXML_ENABLE_VISIBILITY=1 >"$OPTB/expat-configure.log"
opt_make "$EX_B/lib" >"$OPTB/expat-make.log"
opt_dylib libexpat.1.dylib 8 7 -force_load "$EX_B/lib/.libs/libexpat.a"
opt_alias libexpat.1.dylib libexpat.dylib
