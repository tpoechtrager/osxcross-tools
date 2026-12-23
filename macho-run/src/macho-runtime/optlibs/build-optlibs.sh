# Sourced by build.sh when OPTLIBS is set: open source libraries as /usr/lib dylibs of the runtime. OPTLIBS is "all"
# or names of OPT_ALL, separated by spaces or commas. Each library has a script <name>.sh here; a library for which
# the SDK has no stub is skipped. It uses the variables and functions of build.sh: B, O, SDK, CF, LD, J, TMPDIR, par,
# wait_jobs, run, step.
OPTD=$B/src/macho-runtime/optlibs
. "$OPTD/optlib-names.sh"
OPT_LIST=$(optlib_list "$OPTLIBS") || exit 1
OPTB=$O/optbuild
# The unpacked sources of this runtime (one directory per variant, as variants can be built at the same time).
OPTX=$TMPDIR/optlibs/src/$(basename "$O")
rm -rf "$OPTB" "$OPTX"
mkdir -p "$OPTB"
# The license texts of the libraries and, in sources.txt, a line with file name, SHA-256 and URL for every archive.
OPT_LIC=$O/licenses
mkdir -p "$OPT_LIC"
: >"$OPT_LIC/sources.txt"
case $EMU_ARCH in
  x86_64 | i386) OPT_HOST=$EMU_ARCH-apple-darwin ;;
  arm64 | arm64e) OPT_HOST=aarch64-apple-darwin ;;
  *) OPT_HOST=arm-apple-darwin ;; # 32-bit ARM and arm64_32 (32-bit pointers)
esac

# opt_fetch <file name> <sha256> <url>...: download into TMPDIR/optlibs (each URL in turn), check the SHA-256 and
# unpack into a directory of its own, anew each time: only the checked archive is kept between builds. Sets OPT_SRC
# to the top directory of the archive and adds the line of the archive to sources.txt, with the first URL.
opt_fetch() {
  local f=$1 sum=$2 d=$TMPDIR/optlibs u got
  shift 2
  echo "$f $sum $1" >>"$OPT_LIC/sources.txt"
  mkdir -p "$d/archives"
  if [ ! -f "$d/archives/$f" ]; then
    for u in "$@"; do
      echo "Fetching $u" >&2
      curl -fsSL -o "$d/archives/$f.part" "$u" && mv "$d/archives/$f.part" "$d/archives/$f" && break
    done
  fi
  [ -f "$d/archives/$f" ] || {
    echo "build.sh: cannot fetch $f" >&2
    exit 1
  }
  got=$( (sha256sum "$d/archives/$f" 2>/dev/null || shasum -a 256 "$d/archives/$f") | cut -d' ' -f1)
  [ "$got" = "$sum" ] || {
    echo "build.sh: $d/archives/$f has the wrong checksum ($got)" >&2
    exit 1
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
    echo "build.sh: configure failed in $b" >&2
    tail -30 "$b/config.log" >&2
    exit 1
  }
}

# opt_make <directory> <arguments>...
opt_make() {
  local d=$1
  shift
  SDKROOT=$SDK make -C "$d" -j"$J" "$@" || {
    echo "build.sh: make failed in $d" >&2
    exit 1
  }
}

# opt_dylib <file name> <current version> <compatibility version> <linker inputs>...: link $O/<file name> with the
# install name /usr/lib/<file name>, then check that the runtime has every symbol that the library imports.
opt_dylib() {
  local n=$1 cur=$2 compat=$3
  shift 3
  SDKROOT=$SDK run "$LD" -arch "$EMU_ARCH" -dylib -install_name "/usr/lib/$n" -current_version "$cur" \
    -compatibility_version "$compat" $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" -dead_strip_dylibs "$@" \
    "$O/libhelpers.a" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
  [ -f "$O/$n" ] || {
    echo "build.sh: cannot link $n" >&2
    exit 1
  }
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
    echo "build.sh: $1 imports symbols that the runtime does not have: $missing" >&2
    rm -f "$d/$1"
    exit 1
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
  OPT_SKIP="the SDK lacks the headers$missing"
  case " $(echo "$OPTLIBS" | tr ',' ' ') " in
    *" foundation "*)
      echo "build.sh: OPTLIBS=foundation: $OPT_SKIP ($SDK)" >&2
      exit 1
      ;;
  esac
  return 1
}

# opt_wanted <name>: whether the library is built for this runtime.
opt_wanted() {
  case $1 in
    # The iOS SDKs have no libcurl; programs there link against the library of the runtime.
    curl) return 0 ;;
    # Foundation builds on CoreFoundation and the Objective-C runtime, for x86_64 and arm64 macOS.
    foundation)
      OPT_SKIP="it needs x86_64 or arm64 macOS with CoreFoundation and Objective-C"
      case $EMU_ARCH in x86_64 | arm64) ;; *) return 1 ;; esac
      [ "$EMU_PLATFORM" = macos ] && [ -f "$O/corefoundation-runtime" ] && [ -f "$O/objc-runtime" ] || return 1
      foundation_sdk_check
      ;;
    *) opt_has_stub "$(optlib_stub "$1")" ;;
  esac
}

for opt in $OPT_LIST; do
  if opt_wanted "$opt"; then
    step "Optional library $opt"
    opt_t0=$SECONDS
    . "$OPTD/$opt.sh"
    echo "  $opt: $((SECONDS - opt_t0)) s"
  else
    if [ "$opt" = foundation ]; then
      echo "  optional library $opt: skipped, $OPT_SKIP"
      echo "$OPT_SKIP" >"$O/foundation.skipped"
    else
      echo "  optional library $opt: skipped, the SDK has no $(optlib_stub "$opt")"
    fi
  fi
done
rm -rf "$OPTB" "$OPTX"
