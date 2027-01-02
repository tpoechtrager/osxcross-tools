# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by build.sh unless COREFOUNDATION=0: build CoreFoundation.framework/Versions/A/CoreFoundation from the
# CoreFoundation of swift-corelibs-foundation, in the layout of Darwin (no Swift, no Objective-C bridging): the
# objects have the CFRuntimeBase of Darwin, so the constant strings that Clang emits (CFSTR) work.
# swift-corelibs-foundation-$SCFV.tar.gz comes from GitHub, checked against its SHA-256; the headers of ICU come from
# the tag of swift-foundation-icu with the same version. CoreFoundation is built without ICU (icu-stubs.c).
# swift-corelibs-foundation.patch adapts the sources for this build; mrun-cf.c has the rest. The file
# corefoundation-runtime in the runtime directory tells selftest.sh that CoreFoundation is the real one.
# It uses the variables and functions of build.sh: O, CF, TMPDIR, par, wait_jobs, dylib_link_as, run, step,
# fetch_archive, install_dir.
step "CoreFoundation"
SCFV=6.4.4
SCFSUM=b1348bbb9975bded83626e930e288ded59874d139d2806eda71fca588cc2899f
C=$B/src/macho-runtime/corefoundation
SCF=$TMPDIR/swift-corelibs-foundation-swift-$SCFV-RELEASE
if [ ! -f "$SCF/.mrun-patched" ]; then
  echo "Fetching swift-corelibs-foundation $SCFV into $SCF" >&2
  fetch_archive "$TMPDIR/swift-corelibs-foundation-$SCFV.tar.gz" "$SCFSUM" \
    "https://github.com/swiftlang/swift-corelibs-foundation/archive/refs/tags/swift-$SCFV-RELEASE.tar.gz" || {
    echo "build.sh: cannot fetch swift-corelibs-foundation-$SCFV.tar.gz" >&2
    exit 1
  }
  scftmp=$(mktemp -d "$SCF.XXXXXX")
  tar -xzf "$TMPDIR/swift-corelibs-foundation-$SCFV.tar.gz" -C "$scftmp" --strip-components=1
  patch -s -p1 -d "$scftmp/Sources/CoreFoundation" < "$C/swift-corelibs-foundation.patch" || {
    echo "build.sh: swift-corelibs-foundation.patch does not apply" >&2
    exit 1
  }
  touch "$scftmp/.mrun-patched"
  install_dir "$scftmp" "$SCF" .mrun-patched
fi
ICU=$TMPDIR/swift-foundation-icu-$SCFV
# The commit of the tag. A checkout of another commit or with changed files is fetched again.
ICUCOMMIT=f986d0728da0766cf81f371521b909d4a11681d2
icu_ok() {
  [ -f "$ICU/icuSources/include/_foundation_unicode/utypes.h" ] &&
    [ "$(git -C "$ICU" rev-parse HEAD 2>/dev/null)" = "$ICUCOMMIT" ] &&
    [ -z "$(git -C "$ICU" status --porcelain --ignored -- icuSources/include)" ]
}
if ! icu_ok; then
  echo "Fetching the headers of swift-foundation-icu $SCFV into $ICU" >&2
  rm -rf "$ICU"
  git -c advice.detachedHead=false clone $CLONE_V --depth 1 --filter=blob:none --sparse --branch "swift-$SCFV-RELEASE" \
    https://github.com/swiftlang/swift-foundation-icu.git "$ICU" >&2 &&
    git -C "$ICU" sparse-checkout set icuSources/include >&2 && icu_ok || {
    rm -rf "$ICU"
    echo "build.sh: cannot fetch commit $ICUCOMMIT of swift-foundation-icu $SCFV" >&2
    exit 1
  }
fi
S=$SCF/Sources/CoreFoundation
CFF="$CF -w -fblocks -fconstant-cfstrings -DCF_BUILDING_CF -DDEPLOYMENT_RUNTIME_SWIFT=0 -DDEPLOYMENT_RUNTIME_OBJC=0
  -DHAVE_STRUCT_TIMESPEC -DMRUN_CF=1 -DU_SHOW_CPLUSPLUS_API=0 -I$S/include -I$C/include -I$S/internalInclude
  -I$ICU/icuSources/include -include $S/internalInclude/CoreFoundation_Prefix.h"
[ "$MACHO_RUN_ARCH" = arm64e ] && CFF="-include $C/mrun-cf-ptrauth.h $CFF"
mkdir -p "$O/cfobj"
rm -f "$O"/cfobj/*.o
for f in "$S"/*.c; do
  case ${f##*/} in CFWindowsUtilities.c | CFTimeZone_WindowsMapping.c) continue ;; esac
  x=
  [ "${f##*/}" = CFRunLoop.c ] && x="-include $C/mrun-cf-mach.h"
  par clang $CFF $x -c "$f" -o "$O/cfobj/$(basename "$f" .c).o"
done
par clang $CFF -fvisibility=hidden -c "$C/mrun-cf.c" -o "$O/cfobj/mrun-cf.o"
par clang $CFF -fvisibility=hidden -c "$C/icu-stubs.c" -o "$O/cfobj/icu-stubs.o"
# The classes of Foundation that Xcode's ld imports from CoreFoundation (usrlib/foundation.c).
par clang $CF -ffreestanding -fvisibility=hidden -DFOUNDATION_CLASSES='X(NSArray) X(NSDictionary) X(NSInputStream)' \
  -c "$B/src/macho-runtime/usrlib/foundation.c" -o "$O/cfobj/foundation-classes.o"
wait_jobs
rm -f "$O/CoreFoundation"
# Functions of libSystem for the run loop that the stubs of the SDKs lack: -U binds them when the program starts.
CF_FLAT="-U _mk_timer_create -U _mk_timer_destroy -U _mk_timer_arm -U _mk_timer_cancel
  -U __dispatch_get_main_queue_port_4CF -U __dispatch_main_queue_callback_4CF"
dylib_link_as CoreFoundation /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation \
  -alias_list "$S/SymbolAliases" -no_warn_inits $CF_FLAT "$O"/cfobj/*.o
touch "$O/corefoundation-runtime"
