# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by build.sh when the runtime gets optional libraries (OPT_LIST and OPT_MODE of optlib_selection): open
# source libraries as /usr/lib dylibs of the runtime, Security with LibreSSL, and Foundation. Each library has a script
# <name>.sh here, which runs in a subshell of its own; a library for which the SDK has no stub is skipped. With
# OPT_MODE=default a library that cannot be built is left out: its files are removed and a line goes to
# <runtime directory>.skipped (name, what makes a retry useful, reason). The scripts use the variables and functions of
# build.sh: B, O, SDK, CF, LD, J, TMPDIR, par, wait_jobs, run, step.
OPTD=$B/src/macho-runtime/optlibs
OPTB=$O/optbuild
# The unpacked sources of this runtime (one directory per variant, as variants can be built at the same time).
OPTX=$TMPDIR/optlibs/src/$(basename "$O")
rm -rf "$OPTB" "$OPTX"
mkdir -p "$OPTB"
NC_B=$OPTB/ncurses # libedit uses the headers there
# The license texts of the libraries and, in sources.txt, a line with file name, SHA-256 and URL for every archive.
OPT_LIC=$O/licenses
mkdir -p "$OPT_LIC"
: >"$OPT_LIC/sources.txt"
case $MACHO_RUN_ARCH in
  x86_64 | i386) OPT_HOST=$MACHO_RUN_ARCH-apple-darwin ;;
  arm64 | arm64e) OPT_HOST=aarch64-apple-darwin ;;
  *) OPT_HOST=arm-apple-darwin ;; # 32-bit ARM and arm64_32 (32-bit pointers)
esac

# opt_die <reason>: stop the build of the current library.
opt_die() {
  echo "$*" >"$OPTB/reason"
  echo "build.sh: $*" >&2
  exit 1
}

# opt_fetch <file name> <sha256> <url>...: download into TMPDIR/optlibs (each URL in turn), check the SHA-256 and
# unpack into a directory of its own, anew each time: only the checked archive is kept between builds. Sets OPT_SRC
# to the top directory of the archive and adds the line of the archive to sources.txt, with the first URL.
opt_fetch() {
  local f=$1 sum=$2 d=$TMPDIR/optlibs
  shift 2
  grep -qxF -e "$f $sum $1" "$OPT_LIC/sources.txt" || echo "$f $sum $1" >>"$OPT_LIC/sources.txt"
  mkdir -p "$d/archives"
  fetch_archive "$d/archives/$f" "$sum" "$@" || {
    echo "fetch:$f $sum $*" >"$OPTB/retry"
    opt_die "cannot download $f"
  }
  rm -rf "$OPTX/$f"
  mkdir -p "$OPTX/$f"
  tar -xf "$d/archives/$f" -C "$OPTX/$f" --no-same-owner
  OPT_SRC=$(echo "$OPTX/$f"/*)
  OPT_CONFIG_GUESS=$(ls "$OPT_SRC/config.guess" "$OPT_SRC"/*/config.guess 2>/dev/null | head -1)
}

# opt_license <library> <file>...: copy the license texts into licenses/<library> of the runtime.
opt_license() {
  local d=$OPT_LIC/$1
  shift
  mkdir -p "$d"
  cp "$@" "$d/"
}

# opt_configure <build directory> <source directory> <arguments>...: cross configure for the runtime. Configure tests
# link against the SDK, so a function that the SDK has and the runtime lacks is found by them; opt_dylib reports it.
# pkg-config is off: one in PATH for the target would add the headers and libraries of the host toolchain.
opt_configure() {
  local b=$1 s=$2
  shift 2
  mkdir -p "$b"
  (cd "$b" && env SDKROOT="$SDK" CC="$CLANG_DIR/clang $CF -w -fuse-ld=$LD" CPP="$CLANG_DIR/clang $CF -E" \
    CFLAGS=-O2 AR="$CLANG_DIR/llvm-ar" RANLIB="$CLANG_DIR/llvm-ranlib" NM="$CLANG_DIR/llvm-nm" LD="$LD" \
    STRIP="$CLANG_DIR/llvm-strip" BUILD_CC="$CLANG_DIR/clang" PKG_CONFIG=false \
    "$s/configure" --build="$(sh "$OPT_CONFIG_GUESS")" --host="$OPT_HOST" --prefix=/usr "$@") || {
    tail -30 "$b/config.log" >&2
    opt_die "configure failed in $b"
  }
}

# opt_make <directory> <arguments>...
opt_make() {
  local d=$1
  shift
  SDKROOT=$SDK make -C "$d" -j"$J" "$@" || opt_die "make failed in $d"
}

# opt_dylib <file name> <current version> <compatibility version> <linker inputs>...: link $O/<file name> with the
# install name /usr/lib/<file name>, then check that the runtime has every symbol that the library imports.
opt_dylib() {
  local n=$1 cur=$2 compat=$3
  shift 3
  SDKROOT=$SDK run "$LD" -arch "$MACHO_RUN_ARCH" -dylib -install_name "/usr/lib/$n" -current_version "$cur" \
    -compatibility_version "$compat" $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" -dead_strip_dylibs "$@" \
    "$O/libhelpers.a" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
  [ -f "$O/$n" ] || opt_die "cannot link $n"
  opt_check_imports "$n"
}

# opt_check_imports <file name> [directory of the file, default the runtime]
opt_check_imports() {
  local missing d=${2:-$O}
  "$CLANG_DIR/llvm-nm" -g --defined-only "$O/libc.a" "$O/libhelpers.a" "$O"/*.dylib \
    $([ -z "${2:-}" ] || echo "$d/CoreFoundation" "$d/Foundation") 2>/dev/null |
    awk 'NF == 3 { print $3 }' | sort -u >"$OPTB/defined"
  missing=$("$CLANG_DIR/llvm-nm" -u "$d/$1" | awk '{ print $NF }' | sort -u | comm -23 - "$OPTB/defined" |
    grep -vx -e dyld_stub_binder | tr '\n' ' ')
  [ -z "$missing" ] || {
    rm -f "$d/$1"
    opt_die "$1 imports symbols that the runtime does not have: $missing"
  }
}

# opt_alias <file name> <other names>...: symlinks for programs that load a library by another name (dlopen).
opt_alias() {
  local n=$1 a
  shift
  for a in "$@"; do ln -sf "$n" "$O/$a"; done
}

opt_has_stub() { [ -e "$SDK/usr/lib/$1.tbd" ] || [ -e "$SDK/usr/lib/$1.dylib" ]; }

# The headers of the SDK that the Foundation sources and foundation/ include. Sets OPT_SKIP and fails if one is
# missing; if OPTLIBS names foundation (not only "all"), the build stops.
foundation_sdk_check() {
  local h missing=
  for h in bsm/audit.h dispatch/dispatch.h libkern/OSAtomic.h mach-o/dyld.h mach/mach_vm.h objc/runtime.h os/log.h \
    os/object.h servers/bootstrap.h spawn.h vproc.h xpc/xpc.h; do
    [ -e "$SDK/usr/include/$h" ] || missing="$missing $h"
  done
  for h in CoreFoundation/Headers/CFBase.h CoreGraphics/Headers/CGGeometry.h; do
    [ -e "$SDK/System/Library/Frameworks/${h%%/*}.framework/${h#*/}" ] || missing="$missing ${h##*/}"
  done
  [ -z "$missing" ] && return 0
  OPT_SKIP="the SDK lacks the headers$missing" OPT_WARN=1
  case " $(echo "$OPTLIBS" | tr ',' ' ') " in
    *" foundation "*)
      echo "build.sh: OPTLIBS=foundation: $OPT_SKIP ($SDK)" >&2
      exit 1
      ;;
  esac
  return 1
}

# opt_wanted <name>: whether the library is built for this runtime. Else OPT_SKIP has the reason, and OPT_WARN is 1
# when the SDK and the architecture should have it.
opt_wanted() {
  OPT_WARN=0 OPT_SKIP="the SDK has no $(optlib_stub "$1")"
  case $1 in
    # The iOS SDKs have no libcurl; programs there link against the library of the runtime.
    curl)
      # On macOS, configure links these frameworks, which the 10.13 core SDK lacks. OPTLIBS goes on and fails there.
      [ "$OPT_MODE" = default ] || return 0
      local f missing=
      for f in CoreFoundation CoreServices SystemConfiguration; do
        [ -d "$SDK/System/Library/Frameworks/$f.framework" ] || missing="$missing $f"
      done
      OPT_SKIP="the SDK lacks the frameworks$missing" OPT_WARN=1
      [ -z "$missing" ]
      ;;
    # build.sh links the Security without LibreSSL for x86_64, arm64 and arm64e macOS with CoreFoundation.
    security)
      OPT_SKIP="it needs x86_64, arm64 or arm64e macOS with CoreFoundation"
      [ -f "$O/Security" ]
      ;;
    # Foundation builds on CoreFoundation and the Objective-C runtime, for x86_64 and arm64 macOS.
    foundation)
      OPT_SKIP="it needs x86_64 or arm64 macOS with CoreFoundation and Objective-C"
      case $MACHO_RUN_ARCH in x86_64 | arm64) ;; *) return 1 ;; esac
      [ "$MACHO_RUN_PLATFORM" = macos ] && [ -f "$O/corefoundation-runtime" ] && [ -f "$O/objc-runtime" ] || return 1
      foundation_sdk_check
      ;;
    *) opt_has_stub "$(optlib_stub "$1")" ;;
  esac
}

# opt_skip <name> <retry> <reason>: record a library that OPT_MODE=default leaves out. <retry> is "-", or what
# build-all.sh checks to build the runtime again: "program:<names>" or "fetch:<file name> <sha256> <url>...".
opt_skip() {
  printf '%s\t%s\t%s\n' "$1" "$2" "$3" >>"$O.skipped"
  echo "WARNING: library $1 left out of the runtime $(basename "$O"): $3" >&2
  [ "$1" != foundation ] || echo "$3" >"$O/foundation.skipped"
}

# opt_build <name>: run <name>.sh. With OPT_MODE=default, what a failed one wrote into the runtime is removed.
opt_build() {
  local opt=$1 t0=$SECONDS rc f reason retry
  step "Optional library $opt"
  ls -A "$O" >"$OPTB/files"
  ls -A "$OPT_LIC" >"$OPTB/license-files"
  cp "$OPT_LIC/sources.txt" "$OPTB/sources.txt"
  rm -f "$OPTB/reason" "$OPTB/retry"
  # Not as a condition of if or ||: bash would ignore set -e in the script.
  set +e
  (
    set -e
    . "$OPTD/$opt.sh"
  )
  rc=$?
  set -e
  if [ $rc = 0 ]; then
    echo "  $opt: $((SECONDS - t0)) s"
    return
  fi
  [ "$OPT_MODE" = default ] || exit 1
  for f in $(ls -A "$O"); do
    grep -qxF -e "$f" "$OPTB/files" || rm -rf "${O:?}/$f"
  done
  for f in $(ls -A "$OPT_LIC"); do
    grep -qxF -e "$f" "$OPTB/license-files" || rm -rf "${OPT_LIC:?}/$f"
  done
  cp "$OPTB/sources.txt" "$OPT_LIC/sources.txt"
  reason=$(cat "$OPTB/reason" 2>/dev/null) || reason="the build failed"
  retry=$(cat "$OPTB/retry" 2>/dev/null) || retry=-
  opt_skip "$opt" "$retry" "$reason"
}

for opt in $OPT_LIST; do
  if ! opt_wanted "$opt"; then
    if [ "$OPT_MODE" = default ] && [ "$OPT_WARN" = 1 ]; then
      opt_skip "$opt" - "$OPT_SKIP"
    else
      echo "  optional library $opt: skipped, $OPT_SKIP"
      [ "$opt" != foundation ] || echo "$OPT_SKIP" >"$O/foundation.skipped"
    fi
    continue
  fi
  if [ "$OPT_MODE" = default ] && [ "$opt" = edit ] && [ ! -f "$O/libncurses.5.4.dylib" ]; then
    opt_skip edit - "it needs ncurses, which was not built"
    continue
  fi
  missing=
  for f in $(optlib_programs "$opt"); do
    command -v "$f" >/dev/null 2>&1 || missing="$missing $f"
  done
  if [ -n "$missing" ]; then
    [ "$OPT_MODE" = default ] || {
      echo "build.sh: library $opt: the host lacks$missing" >&2
      exit 1
    }
    opt_skip "$opt" "program:${missing# }" "the host lacks$missing"
    continue
  fi
  opt_build "$opt"
done
rm -rf "$OPTB" "$OPTX"
