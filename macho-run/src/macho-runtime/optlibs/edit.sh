# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# libedit (NetBSD's editline with its readline interface) as libedit.3, also loaded as libreadline. It uses the
# ncurses of OPTLIBS, built just before. The C library has no vis family: libedit builds its own.
opt_fetch libedit-20260512-3.1.tar.gz 432d5e7ea8b0116dd39f2eca7bc11d0eed77faa6b77ea526ace89907c23ea4a0 \
  https://thrysoee.dk/editline/libedit-20260512-3.1.tar.gz
[ -f "$O/libncurses.5.4.dylib" ] || opt_die "libedit needs ncurses, which this SDK has no stub for"
opt_license libedit "$OPT_SRC/COPYING"
ED_B=$OPTB/libedit
opt_configure "$ED_B" "$OPT_SRC" --disable-shared --enable-static --disable-examples --enable-widec \
  CPPFLAGS="-I$NC_B/include" LDFLAGS="-L$O" ac_cv_func_vis=no ac_cv_func_unvis=no ac_cv_func_strvis=no \
  ac_cv_func_strunvis=no >"$OPTB/libedit-configure.log"
opt_make "$ED_B/src" >"$OPTB/libedit-make.log"
opt_dylib libedit.3.dylib 3.0 2 -force_load "$ED_B/src/.libs/libedit.a" "$O/libncurses.5.4.dylib"
opt_alias libedit.3.dylib libedit.dylib libedit.2.dylib libedit.3.0.dylib libreadline.dylib
