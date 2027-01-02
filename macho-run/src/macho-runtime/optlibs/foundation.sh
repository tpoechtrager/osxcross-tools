# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# CoreFoundation.framework and Foundation.framework of Darling (https://github.com/darlinghq), for x86_64 and arm64
# macOS. Both replace what build.sh built before: CoreFoundation the one of corefoundation/ (Darling's has the
# Objective-C bridging and the core classes), Foundation the stand-in of usrlib/foundation.c. libobjc stays ours.
# foundation/ has what the sources take from private headers (include/), our own functions (compat.c) and the
# changes to the sources (*.patch). Darling also has files under the GPL (not the LGPL). APSL code, which
# CoreFoundation mostly is, cannot be combined with them: they are not copied into the build tree, and the build
# stops if a compiled file depends on one (foundation/check-deps.py).
FND=$OPTD/foundation
# The pinned commits, as GitHub's source archives.
fnd_fetch() { # <repository> <commit> <sha256>
  opt_fetch "$1-$2.tar.gz" "$3" "https://github.com/darlinghq/$1/archive/$2.tar.gz"
}
FNDB=$OPTB/foundation
mkdir -p "$FNDB/gen/CoreFoundation" "$FNDB/gen/unicode" "$FNDB/cfobj" "$FNDB/obj" "$FNDB/stage" "$FNDB/cf" "$FNDB/fnd"
# fnd_copy <directory>: copy the unpacked repository to it without the files that have a GPL notice, and list
# those in <directory>.gpl. The license texts name the GPL too. Two files that Bison generated have the GPL with an
# exception that lifts it for its output.
fnd_copy() {
  (cd "$OPT_SRC" &&
    { grep -rlI -e 'GNU General Public' -e 'SPDX-License-Identifier: *GPL' . || true; } |
    while IFS= read -r f; do
      case ${f##*/} in
        LICENSE*) continue ;;
        NSPredicateParser.tab.[ch]) if grep -q 'special exception' "$f"; then continue; fi ;;
      esac
      printf '%s\n' "$f"
    done) >"$1.gpl"
  (cd "$OPT_SRC" && tar -cf - -X "$1.gpl" .) | tar -xf - -C "$1"
}
fnd_fetch darling-corefoundation 5d452a4f6406b1639867a0b0648c1cf484547b90 \
  bcbe43ed14ff3a5267c99ba6aa851fd771d9929aec940994e3b4b41f7eaa2efd
fnd_copy "$FNDB/cf"
fnd_fetch darling-foundation 6015d6c2fb472c546368d4cb42154f672ce40ca4 \
  78c2b739cfc220f4ddaee48c2bb86c221119aa21e1d8b2d5975d7412248ccccc
fnd_copy "$FNDB/fnd"
# The submodule of darling-corefoundation: most public CF headers and CFURLComponents.
fnd_fetch darling-swift-corelibs-foundation bec43f6507ca3f8373b51e97b1cfb80b58ce8845 \
  0d471391ec3ccb367dd22693bfec69f0df870e14c714a1059626df923defac80
rmdir "$FNDB/cf/submodules/swift-corelibs-foundation"
mkdir "$FNDB/cf/submodules/swift-corelibs-foundation"
fnd_copy "$FNDB/cf/submodules/swift-corelibs-foundation"
for p in "$FND"/corefoundation-*.patch; do
  [ ! -f "$p" ] || patch -s -p1 -d "$FNDB/cf" <"$p" || opt_die "$p does not apply"
done
for p in "$FND"/foundation-*.patch; do
  [ ! -f "$p" ] || patch -s -p1 -d "$FNDB/fnd" <"$p" || opt_die "$p does not apply"
done

# The headers of ICU are those of build-corefoundation.sh, under the names that Darling includes.
for f in "$ICU"/icuSources/include/_foundation_unicode/*.h; do
  echo "#include <_foundation_unicode/${f##*/}>" >"$FNDB/gen/unicode/${f##*/}"
done
# Where the SDK has CFCGTypes.h, its CoreGraphics headers need the types of it; the one of Darling is older.
CGTYPES=$SDK/System/Library/Frameworks/CoreFoundation.framework/Headers/CFCGTypes.h
if [ -f "$CGTYPES" ]; then
  ln -s "$CGTYPES" "$FNDB/gen/CoreFoundation/"
else
  # Darling's own would define CGPoint and the other types a second time.
  echo '#include <CoreGraphics/CGGeometry.h>' >"$FNDB/gen/CoreFoundation/CFCGTypes.h"
fi
# foundation/open-sdk/ has what the open SDK lacks. Its CoreGraphics headers are searched after the SDK
# (-idirafter); the headers of Foundation replace Darling's, which need the Apple event types or CFNetwork.
[ -d "$SDK/System/Library/Frameworks/CoreServices.framework/Frameworks/AE.framework" ] ||
  cp "$FND"/open-sdk/Foundation/NSAppleEvent*.h "$FNDB/fnd/include/Foundation/"
[ -d "$SDK/System/Library/Frameworks/CFNetwork.framework" ] ||
  cp "$FND/open-sdk/Foundation/NSURLError.h" "$FNDB/fnd/include/Foundation/"

D=$FNDB
FNDF="$CF -w -fblocks -fconstant-cfstrings -fobjc-exceptions -fexceptions
  -include $FND/include/mrun-prefix.h -include $D/cf/CoreFoundation_Prefix.h -include $D/cf/macros.h
  -DDARLING -DDEPLOYMENT_TARGET_MACOSX=1 -DINCLUDE_OBJC -D__CONSTANT_CFSTRINGS__=1 -D__CONSTANT_STRINGS__=1
  -DOBJC_OLD_DISPATCH_PROTOTYPES=1 -I$FND/include -I$D/gen -I$ICU/icuSources/include -I$D/cf/include -I$D/cf
  -I$D/cf/include/CoreFoundation -I$D/fnd/include -I$D/fnd/include/Foundation -I$D/fnd/internal_include -I$D/fnd/src
  -idirafter $FND/open-sdk"
FNDF_CF="-DCF_BUILDING_CF -DU_SHOW_DRAFT_API=1 -DU_SHOW_CPLUSPLUS_API=0 -DDISPATCH_SUPPORT=1"

# fnd_sources <CMakeLists.txt> <variable>: the files of one list.
fnd_sources() {
  sed -n "/^set($2\$/,/^)/p" "$1" | sed -e 1d -e '$d' -e 's/#.*//' -e 's/[[:space:]]//g' | grep -v -e '^$' -e '\$' |
    awk '!seen[$0]++'
}
# Left out as well: what needs XPC, libxml2, CFNetwork or AppleScript.
fnd_unwanted() {
  case ${1##*/} in
    *XPC* | CFForwardingPrep.S | NSXML* | NSNetServices.m | *AppleScript* | *AppleEvent* | NSAEDescriptor* | \
      NSScript* | NSUserScriptTask.m)
      return 0
      ;;
  esac
  return 1
}
# fnd_compile <object directory> <source directory> <flags> <file>...
fnd_compile() {
  local o=$1 s=$2 flags=$3 f x n
  shift 3
  for f in "$@"; do
    # Left out by fnd_copy. A file of the CMake lists that is missing for another reason fails to compile.
    case $f in submodules/*) ;; *) ! grep -qxF "./$f" "$s.gpl" || continue ;; esac
    fnd_unwanted "$f" && continue
    n=${f##*/}
    case $f in
      *.S) par clang $CF -MD -MF "$o/$n.d" -I"$D/cf" -I"$D/cf/include/CoreFoundation" -c "$s/$f" -o "$o/$n.o" ;;
      *.c)
        x="-x objective-c"
        [ "$n" != CFRunLoop.c ] || x="$x -DMRUN_CF_DARLING -include $B/src/macho-runtime/corefoundation/mrun-cf-mach.h"
        case $f in *CFURLComponents*)
          x="-x c -I$D/cf/cfurlcomponents-shim"
          x="$x -idirafter $D/cf/submodules/swift-corelibs-foundation/CoreFoundation/Base.subproj"
          ;;
        esac
        par clang $FNDF $flags $x -MD -MF "$o/$n.d" -c "$s/$f" -o "$o/$n.o"
        ;;
      *) par clang $FNDF $flags -MD -MF "$o/$n.d" -c "$s/$f" -o "$o/$n.o" ;;
    esac
  done
}
SCFD=submodules/swift-corelibs-foundation/CoreFoundation/URL.subproj
fnd_compile "$D/cfobj" "$D/cf" "$FNDF_CF" $(fnd_sources "$D/cf/CMakeLists.txt" cf_c_sources) \
  $(fnd_sources "$D/cf/CMakeLists.txt" cf_sources) $SCFD/CFURLComponents.c $SCFD/CFURLComponents_URIParser.c \
  cfurlcomponents-shim/CFURLComponentsRegistration.c
fnd_compile "$D/obj" "$D/fnd" -DNSBUILDINGFOUNDATION=1 $(fnd_sources "$D/fnd/CMakeLists.txt" foundation_sources)
par clang $FNDF $FNDF_CF -fvisibility=hidden -x objective-c -MD -MF "$D/cfobj/0-compat.d" \
  -c "$FND/compat.c" -o "$D/cfobj/0-compat.o"
par clang $FNDF $FNDF_CF -DMRUN_CF_DARLING -fvisibility=hidden -x c -DOS_OBJECT_USE_OBJC=0 \
  -MD -MF "$D/cfobj/mrun-cf.d" -c "$B/src/macho-runtime/corefoundation/mrun-cf.c" -o "$D/cfobj/mrun-cf.o"
par clang $FNDF -DNSBUILDINGFOUNDATION=1 -MD -MF "$D/obj/compat-foundation.d" -c "$FND/compat-foundation.m" \
  -o "$D/obj/compat-foundation.o"
par clang $FNDF -DNSBUILDINGFOUNDATION=1 -MD -MF "$D/obj/url-loading.d" -c "$FND/url-loading.m" \
  -o "$D/obj/url-loading.o"
wait_jobs

# No compiled file may depend on a file with a GPL notice.
python3 "$FND/check-deps.py" "$SDK" "$D"/cfobj/*.d "$D"/obj/*.d || exit 1

# The ICU functions that both import, as stubs that fail (corefoundation/gen-icu-stubs.py).
fnd_icu_stubs() { # <output .c> <object directory>
  "$CLANG_DIR/llvm-nm" -u "$2"/*.o >"$1.nm" || exit 1
  # mrun-cf.c has u_strlen and u_charsToUChars.
  awk '{ print $NF }' "$1.nm" | { grep -E '^_(u[a-z]*_|u_|UCNV_)' || true; } | sort -u |
    { grep -v -e '^_uuid_' -e '^_u_charsToUChars$' -e '^_u_strlen$' || true; } >"$1.names"
  python3 "$B/src/macho-runtime/corefoundation/gen-icu-stubs.py" "$ICU/icuSources/include" <"$1.names" >"$1" || exit 1
}
for n in cfobj obj; do
  fnd_icu_stubs "$D/icu-stubs-$n.c" "$D/$n"
  run clang $CF -w -I"$ICU/icuSources/include" -DU_SHOW_CPLUSPLUS_API=0 -fvisibility=hidden \
    -c "$D/icu-stubs-$n.c" -o "$D/$n/icu-stubs.o"
done

# Linked and checked in a staging directory, and moved into the runtime only when everything succeeded. The open SDK's
# libSystem stub lacks some functions that the runtime has; -U binds them by a flat lookup when the program starts.
U=$D/cf
fnd_rt=$O
O=$FNDB/stage
dylib_link_as CoreFoundation /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation \
  -compatibility_version 150 -current_version 1153.18 -no_warn_inits -alias_list "$U/SymbolAliases" \
  -U _bootstrap_look_up2 -U _bootstrap_register2 -U _voucher_copy $CF_FLAT \
  -alias '_OBJC_CLASS_$___NSCFConstantString' ___CFConstantStringClassReference \
  -sectcreate __UNICODE __csbitmaps "$U/CFCharacterSetBitmaps.bitmap" \
  -sectcreate __UNICODE __properties "$U/CFUniCharPropertyDatabase.data" \
  -sectcreate __UNICODE __data "$U/CFUnicodeData-L.mapping" -segprot __UNICODE r r \
  "$D"/cfobj/*.o "$fnd_rt/libobjc.A.dylib" "$fnd_rt/libc++abi.dylib" "$fnd_rt/libhelpers.a"
dylib_link_as Foundation /System/Library/Frameworks/Foundation.framework/Versions/C/Foundation \
  -compatibility_version 300 -current_version 1349 -no_warn_inits -reexport_library "$O/CoreFoundation" \
  -reexport_library "$fnd_rt/libobjc.A.dylib" -unexported_symbol "_xpc_*" -unexported_symbol "__xpc_*" "$D"/obj/*.o \
  "$fnd_rt/libc++abi.dylib" "$fnd_rt/libhelpers.a"
O=$fnd_rt
opt_check_imports CoreFoundation "$FNDB/stage"
opt_check_imports Foundation "$FNDB/stage"

L=$FNDB/stage/licenses
mkdir -p "$L"
cp "$D/cf/LICENSE" "$L/darling-corefoundation-LICENSE"
cp "$D/cf/APPLE_LICENSE" "$L/APPLE_LICENSE"
cp "$D/cf/THIRD-PARTY-NOTICES.md" "$L/darling-corefoundation-THIRD-PARTY-NOTICES.md"
cp "$D/fnd/LICENSE" "$L/darling-foundation-LICENSE"
cp "$D/fnd/THIRD-PARTY-NOTICES.md" "$L/darling-foundation-THIRD-PARTY-NOTICES.md"
cp "$D/fnd/LICENSES/Apache-2.0.txt" "$L/Apache-2.0.txt"
mkdir -p "$O/licenses"
rm -rf "$O/licenses/foundation"
mv "$L" "$O/licenses/foundation"
mv "$FNDB/stage/CoreFoundation" "$FNDB/stage/Foundation" "$O/"
touch "$O/foundation-runtime"
