# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# ncurses 6.5 with the ABI of the SDK (--with-abi-version=5, wide characters) as libncurses.5.4, libform.5.4,
# libmenu.5.4 and libpanel.5.4. The SDKs from macOS 15 on declare a second set of names, $NCURSES60, for a cchar_t
# with ext_color (ncurses-abi60.txt: the NCURSES_EXPORT_ABI60 declarations of curses.h of the macOS 27 SDK). Where
# the stub has these names, the library is built with ext colors; the plain names of the functions that take a
# cchar_t do not touch ext_color (ncurses-oldabi.c), as older programs have no room for it.
opt_fetch ncurses-6.5.tar.gz 136d91bc269a9a5785e5f9e980bc76ab57428f604ce3e5a5a90cebc767971cc6 \
  https://ftp.gnu.org/gnu/ncurses/ncurses-6.5.tar.gz https://invisible-mirror.net/archives/ncurses/ncurses-6.5.tar.gz
opt_license ncurses "$OPT_SRC/COPYING"
NC_SRC=$OPTB/ncurses-src
cp -r "$OPT_SRC" "$NC_SRC"
# A terminfo database has subdirectories named by the first letter (Linux) or by its hex code (macOS): read both.
python3 - "$NC_SRC/ncurses/tinfo/read_entry.c" <<'PY'
import sys
p = sys.argv[1]
t = open(p).read()
old = """    if (make_dir_filename(filename, limit, path, name)) {
	code = _nc_read_file_entry(filename, tp);
    }
"""
new = old + """    if (code != TGETENT_YES && strlen(path) + strlen(name) + 6 <= limit) {
	_nc_SPRINTF(filename, _nc_SLIMIT(limit) "%s/%02x/%s", path, (unsigned char) *name, name);
	code = _nc_read_file_entry(filename, tp);
    }
"""
assert t.count(old) == 1
open(p, "w").write(t.replace(old, new))
PY
# The iOS SDKs have no sys/ttydev.h, which ncurses includes on Apple's platforms.
python3 - "$NC_SRC/ncurses/tinfo/lib_baudrate.c" <<'PY'
import sys
p = sys.argv[1]
t = open(p).read()
old = "defined(__APPLE__))\n#undef B0\n"
assert t.count(old) == 1
open(p, "w").write(t.replace(old, "(defined(__APPLE__) && __has_include(<sys/ttydev.h>)))\n#undef B0\n"))
PY
NC_EXT=--disable-ext-colors
! grep -q 'NCURSES60' "$SDK/usr/lib/libncurses.5.4.tbd" 2>/dev/null || NC_EXT=--enable-ext-colors
# The fallback entries are compiled with the host's tic and infocmp; without them the library has none.
NC_FALLBACK=
if command -v tic >/dev/null && command -v infocmp >/dev/null; then
  NC_FALLBACK="--with-fallbacks=xterm,xterm-256color,vt100 --with-tic-path=$(command -v tic) --with-infocmp-path=$(command -v infocmp)"
fi
# shellcheck disable=SC2086 # NC_FALLBACK is a list of options
opt_configure "$NC_B" "$NC_SRC" --with-abi-version=5 --enable-widec $NC_EXT --with-chtype=uint32_t \
  --with-mmask-t=uint32_t --disable-ext-numbers --disable-sp-funcs --without-shared --with-normal --without-debug \
  --without-profile --without-ada --without-cxx --without-cxx-binding --with-progs --without-tests \
  --without-manpages --disable-db-install --disable-stripping --enable-overwrite --with-build-cc="$CLANG_DIR/clang" \
  --with-default-terminfo-dir=/usr/share/terminfo \
  --with-terminfo-dirs=/etc/terminfo:/lib/terminfo:/usr/share/terminfo:/usr/local/share/terminfo \
  $NC_FALLBACK >"$OPTB/ncurses-configure.log"
# --with-progs adds the modules of tic to the library; the programs themselves are not built.
for d in include ncurses panel menu form; do
  opt_make "$NC_B/$d" >>"$OPTB/ncurses-make.log"
done
NC_ALIAS=$OPTB/ncurses.alias
: >"$NC_ALIAS"
NC_WRAP=
mkdir -p "$OPTB/ncurses-obj"
(cd "$OPTB/ncurses-obj" && "$CLANG_DIR/llvm-ar" x "$NC_B/lib/libncursesw.a")
if [ "$NC_EXT" = --enable-ext-colors ]; then
  # The functions of ncurses-oldabi.c get their $NCURSES60 name in the objects of ncurses, so that the plain name is
  # free for the wrapper; the others get the second name as an alias.
  NC_WRAPPED=" $( (sed -n 's/^WRAP[A-Z_]*(\([a-z_]*\),.*/\1/p' "$OPTD/ncurses-oldabi.c"
    grep -o 'NEW([a-z_]*)' "$OPTD/ncurses-oldabi.c" | sed -n '/(name)/!s/NEW(\(.*\))/\1/p') | tr '\n' ' ') "
  NC_REDEF=
  for f in $NC_WRAPPED; do NC_REDEF="$NC_REDEF --redefine-sym _$f=_$f\$NCURSES60"; done
  for o in "$OPTB"/ncurses-obj/*.o; do
    # shellcheck disable=SC2086
    "$CLANG_DIR/llvm-objcopy" $NC_REDEF "$o"
  done
  "$CLANG_DIR/llvm-nm" -g --defined-only "$OPTB"/ncurses-obj/*.o | awk 'NF == 3 { print $3 }' | sort -u >"$OPTB/ncurses.syms"
  while read -r f; do
    case "$NC_WRAPPED" in *" $f "*) continue ;; esac
    grep -qx "_$f" "$OPTB/ncurses.syms" && echo "_$f _$f\$NCURSES60" >>"$NC_ALIAS"
  done <"$OPTD/ncurses-abi60.txt"
  run clang $CF -w -I"$NC_B/include" -c "$OPTD/ncurses-oldabi.c" -o "$OPTB/ncurses-oldabi.o"
  NC_WRAP=$OPTB/ncurses-oldabi.o
fi
opt_dylib libncurses.5.4.dylib 5.4 5.4 "$OPTB"/ncurses-obj/*.o $NC_WRAP -alias_list "$NC_ALIAS"
opt_alias libncurses.5.4.dylib libncurses.dylib libcurses.dylib libtermcap.dylib libncursesw.dylib
for f in form menu panel; do
  opt_has_stub lib$f.5.4 || continue
  opt_dylib lib$f.5.4.dylib 5.4 5.4 -force_load "$NC_B/lib/lib${f}w.a" "$O/libncurses.5.4.dylib"
  opt_alias lib$f.5.4.dylib lib$f.dylib lib${f}w.dylib
done
