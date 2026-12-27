#!/usr/bin/env bash
#
# Writes one of the test projects for synchronized folders.
#
# Usage: write-test-project.sh sync-folders|sync-types DIRECTORY
#
# DIRECTORY must not exist. It gets the files of tests/projects/<name>/ and
# the files listed below, of which only the names and places matter to the
# tests. The tests run this script for a temporary directory. For a
# comparison with Xcode, run it and copy DIRECTORY to the Mac.

set -e

[ $# -eq 2 ] || {
  echo "usage: write-test-project.sh sync-folders|sync-types DIRECTORY" >&2
  exit 1
}

case "$1" in
  sync-folders|sync-types) ;;
  *) echo "write-test-project.sh: unknown project: $1" >&2; exit 1 ;;
esac

committed=$(cd "$(dirname "${BASH_SOURCE[0]}")/../projects/$1" && pwd)
mkdir "$2"
cp -R "$committed/." "$2"
cd "$2"

# file PATH LINE...
file() {
  local path=$1
  shift
  # A process for each file is slow on some systems.
  [ -d "${path%/*}" ] || [ "$path" = "${path##*/}" ] || mkdir -p "${path%/*}"
  printf '%s\n' "$@" > "$path"
}

# fn PATH NAME: a source file with a function that returns 0.
fn() {
  file "$1" "int $2(void) { return 0; }"
}

syncFolders() {
  local name path

  file AppSrc/app.h 'int app(void);'
  file AppSrc/app.json '{}'
  file AppSrc/app.xcconfig '// nothing'
  file AppSrc/main.m '#import <Cocoa/Cocoa.h>' \
    'int main(int c, const char **v) { return NSApplicationMain(c, v); }'
  fn Extra/explicit.c f_explicit_c

  file FwSrc/Fw.h '#import <Fw/SubPub.h>' 'int fw(void);'
  file FwSrc/Priv.h 'int priv(void);'
  file FwSrc/Proj.h 'int proj(void);'
  file FwSrc/sub/SubPub.h 'int subpub(void);'
  file FwSrc/impl.m '#import "Fw.h"' '#import "Proj.h"' \
    'int fw(void) { return 0; }'
  file FwSrc/ios_only.m '#error ios_only.m must not be built for macOS'
  fn FwSrc/typed.dat f_typed
  file FwSrc/de.lproj/Localizable.strings '"a" = "c";'
  file FwSrc/en.lproj/Localizable.strings '"a" = "b";'
  file FwSrc/res.json '{}'
  file FwSrc/extra.txt extra
  file FwSrc/zz-res.txt z
  file FwSrc/Plain/p.txt p
  file FwSrc/Raw/a.txt a
  file FwSrc/Raw/b.txt b

  fn Shared/Tool2Main/main2.c main
  fn Shared/s1.c f_s1_c
  fn Shared/s2.c f_s2_c

  file ToolSrc/main.c '#include "helper.h"' 'int main(void) { return HELPER; }'
  file ToolSrc/helper.h '#define HELPER 0'
  for name in Zeta _under a10 a9 ab alpha; do
    fn "ToolSrc/$name.c" "f_${name}_c"
  done
  for path in aa/zz sub/inner sub/deeper/d; do
    fn "ToolSrc/$path.c" "f_$(printf '%s' "$path" | tr / _)_c"
  done
  fn ToolSrc/.hidden.c f_hidden
  fn "ToolSrc/under score.c" f_under_score_c
  fn ToolSrc/Ä-umlaut.c f_Ä_umlaut_c
  file ToolSrc/flags.c 'int f_flags(void) { return SYNC_FLAG; }'
  file ToolSrc/excluded.c '#error excluded.c must not be compiled'
  file ToolSrc/x.cpp 'extern "C" int f_x_cpp() { return 0; }'
  file ToolSrc/mm.m '#import <Foundation/Foundation.h>' \
    'int f_mm_m(void) { return 0; }'
  file ToolSrc/lib.s '.globl _f_lib_s' '_f_lib_s:' ' ret'
  file ToolSrc/Config.xcconfig '// nothing'
  file ToolSrc/data.json '{}'
  file ToolSrc/notes.md notes
  file ToolSrc/raw.txt raw
}

syncTypes() {
  local name number=0 path

  # One file for each file type: f<number>_<name> declares f<number>.
  for name in c.c m.m mm.mm cpp.cpp cc.cc cxx.cxx c++.c++ C.C s.s S.S \
    asm.asm h.h hpp.hpp hh.hh hxx.hxx inl.inl pch.pch modulemap.modulemap \
    def.def defs.defs l.l lm.lm y.y ym.ym metal.metal swift.swift plist.plist \
    strings.strings stringsdict.stringsdict xcstrings.xcstrings json.json \
    txt.txt md.md rtf.rtf html.html png.png jpg.jpg pdf.pdf icns.icns xib.xib \
    storyboard.storyboard xcconfig.xcconfig entitlements.entitlements a.a \
    dylib.dylib tbd.tbd o.o sh.sh py.py; do
    file "$(printf 'Types/f%02d_%s' $number "$name")" "int f$number;"
    number=$((number + 1))
  done
  file Types/sub/nested.c 'int nested;'
  file Types/Makefile 'all:'
  file Types/entry 'no extension'

  mkdir -p Edge2
  : > Edge2/emptyfile.c
  file Edge2/main.c 'int main(void) { return 0; }'
  file Edge2/.hdir/h.c 'int h;'
  file Edge2/noext.dir/inner.c 'int i;'
  file Edge2/realdir/r.c 'int r;'
  ln -s realdir Edge2/lc.xcassets
  ln -s realdir Edge2/ld.bundle
  file Edge2/a.tar.gz x
  file Edge2/up.H ''
  file Edge2/up.SWIFT ''
  file Edge2/up.PNG x
  file Edge2/up.JSON '{}'
  file Edge2/up.Plist '<plist/>'

  for name in Mem MemFlags Plain; do
    file "Exc/$name.c" "int $(printf '%s' "$name" | tr '[:upper:]' '[:lower:]');"
  done
  for name in Both Priv Proj Pub PubPriv; do
    file "Exc/$name.h" ''
  done

  for path in lone/Base.lproj/Lone.storyboard sb2/Base.lproj/Sb2.storyboard \
    two/Base.lproj/Two.storyboard xib/Base.lproj/Xib.xib \
    xib2/Base.lproj/X2.xib; do
    file "Loc/$path" '<document/>'
  done
  for path in mixed/de.lproj/InfoPlist.strings nolproj/Base.strings \
    sb2/Base.lproj/Sb2.strings top/Base.lproj/Localizable.strings \
    top/en.lproj/Localizable.strings two/en.lproj/Two.strings \
    xib/Base.lproj/Xib.strings xib2/Base.lproj/X2.strings; do
    file "Loc/$path" '"a" = "b";'
  done
  file Loc/xib2/en.lproj/X2.strings '"a" = "c";'
  file Loc/top/Base.lproj/Localizable.stringsdict '<plist/>'
  file Loc/mixed/de.lproj/res.txt d
  file Loc/mixed/en.lproj/res.txt e
  file Loc/mixed/en.lproj/code.c 'int code;'

  file Pkgs/A.app/Contents/Info.plist '<plist/>'
  file Pkgs/B.bundle/b.txt x
  file Pkgs/Base.lproj/Main.storyboard '<document/>'
  file Pkgs/Base.lproj/Main.strings '"a" = "b";'
  file Pkgs/en.lproj/Main.strings '"a" = "c";'
  file Pkgs/loc2/Base.lproj/Only.strings '"a" = "b";'
  file Pkgs/sub/N.lproj/n.strings '"a" = "b";'
  file Pkgs/D.xcdatamodeld/D.xcdatamodel/contents '<model/>'
  file Pkgs/Doc.docc/Doc.md '# Doc'
  file Pkgs/F.framework/F x
  file Pkgs/P.xcassets/Contents.json \
    '{"info":{"version":1,"author":"xcode"}}'
  file Pkgs/P.xcassets/AppIcon.appiconset/Contents.json \
    '{"images":[],"info":{"version":1,"author":"xcode"}}'
  file Pkgs/Play.playground/contents.xcplayground '<playground/>'
  file Pkgs/R.rtfd/TXT.rtf '{\rtf1}'
  file Pkgs/S.scnassets/s.dae '<COLLADA/>'
  file Pkgs/X.xcframework/Info.plist '<plist/>'
  file Pkgs/plain.c 'int plain;'
}

case "$1" in
  sync-folders) syncFolders ;;
  sync-types) syncTypes ;;
esac
