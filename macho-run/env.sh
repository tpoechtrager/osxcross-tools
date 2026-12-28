# Shared by the scripts of this directory. Source it.
B=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# CLANG_DIR is the directory of Clang and its LLVM tools, by default that of clang in PATH.
CLANG_DIR=${CLANG_DIR:-$(dirname "$(command -v clang)")}

# MACHO_RUN_SDK_DIR holds the unpacked SDKs.
MACHO_RUN_SDK_DIR=${MACHO_RUN_SDK_DIR:-$B/sdks}

# The architecture and its default minimum version. Without MACHO_RUN_ARCH it is that of the host, for macOS where
# macOS has it.
if [ -z "${MACHO_RUN_ARCH:-}" ]; then
  case $(uname -m) in
    x86_64 | amd64) MACHO_RUN_ARCH=x86_64;;
    aarch64 | arm64) MACHO_RUN_ARCH=arm64;;
    arm*) MACHO_RUN_ARCH=armv7;;
    i?86) MACHO_RUN_ARCH=i386;;
    *) echo "env.sh: no default architecture for a $(uname -m) host, set MACHO_RUN_ARCH" >&2
       return 1 2>/dev/null || exit 1;;
  esac
  [ $MACHO_RUN_ARCH = armv7 ] || MACHO_RUN_PLATFORM=${MACHO_RUN_PLATFORM:-macos}
fi
case $MACHO_RUN_ARCH in
  armv6) MACHO_RUN_VER=4.2;;
  armv7k) MACHO_RUN_VER=2.0;;
  arm64_32) MACHO_RUN_VER=5.0;;
  arm64|arm64e|x86_64) MACHO_RUN_VER=15.0;;
  armv7|armv7s) MACHO_RUN_VER=6.0;;
  i386) MACHO_RUN_VER=10.12;;
  *) echo "env.sh: unknown MACHO_RUN_ARCH '$MACHO_RUN_ARCH' (armv6, armv7, armv7s, armv7k, arm64, arm64e, arm64_32, x86_64, i386)" >&2
     return 1 2>/dev/null || exit 1;;
esac
export MACHO_RUN_VERSION_MIN=${MACHO_RUN_VERSION_MIN:-$MACHO_RUN_VER}
# armv7k and arm64_32 are watchOS architectures: other platform name, other linker option.
if [ "$MACHO_RUN_ARCH" = armv7k ] || [ "$MACHO_RUN_ARCH" = arm64_32 ]; then MACHO_RUN_OS=watchos; MACHO_RUN_LD_MIN=-watchos_version_min; SDKP=WatchOS
else MACHO_RUN_OS=ios; MACHO_RUN_LD_MIN=-ios_version_min; SDKP=iPhoneOS; fi
# arm64 for the other Apple platforms: MACHO_RUN_PLATFORM=ios-sim|tvos|watchos|xros|tvos-sim|watchos-sim|xros-sim|macabi|macos
# (default ios). MACHO_RUN_LD_MIN is then "-platform_version <ld64 name>" and MACHO_RUN_LD_SDK the SDK version
# that follows the minimum version. watchOS is also the platform of armv7k.
MACHO_RUN_LD_SDK=; MACHO_RUN_TSUF=; LDP=; MACHO_RUN_CPU=
# arm64_32 defaults to apple-s4 (ARMv8.3, with the LSE atomics such as casal): the C library and the self tests must
# also run with --native on an ARMv8.0 host.
[ "$MACHO_RUN_ARCH" = arm64_32 ] && MACHO_RUN_CPU=-mcpu=generic
# x86_64 exists for the simulators, Mac Catalyst and macOS only: its default is ios-sim.
if [ "$MACHO_RUN_ARCH" = x86_64 ]; then MACHO_RUN_PLATFORM=${MACHO_RUN_PLATFORM:-ios-sim}; else MACHO_RUN_PLATFORM=${MACHO_RUN_PLATFORM:-ios}; fi
# arm64e: the runtime with signed pointers, for macOS only.
if [ "$MACHO_RUN_ARCH" = arm64e ]; then
  [ "$MACHO_RUN_PLATFORM" = ios ] && MACHO_RUN_PLATFORM=macos
  [ "$MACHO_RUN_PLATFORM" = macos ] || { echo "env.sh: arm64e runs for MACHO_RUN_PLATFORM=macos only, not $MACHO_RUN_PLATFORM" >&2; return 2 2>/dev/null || exit 2; }
fi
# i386 runs for macOS only (the macOS SDKs up to 10.13 have its libraries).
if [ "$MACHO_RUN_ARCH" = i386 ]; then
  [ "$MACHO_RUN_PLATFORM" = ios ] && MACHO_RUN_PLATFORM=macos
  [ "$MACHO_RUN_PLATFORM" = macos ] || { echo "env.sh: i386 runs for MACHO_RUN_PLATFORM=macos only, not $MACHO_RUN_PLATFORM" >&2; return 2 2>/dev/null || exit 2; }
fi
case $MACHO_RUN_ARCH in x86_64) case $MACHO_RUN_PLATFORM in ios-sim|tvos-sim|watchos-sim|xros-sim|macabi|macos) ;;
  *) echo "env.sh: x86_64 runs for MACHO_RUN_PLATFORM=ios-sim, tvos-sim, watchos-sim, xros-sim, macabi or macos, not $MACHO_RUN_PLATFORM" >&2; return 2 2>/dev/null || exit 2;; esac;; esac
if { [ "$MACHO_RUN_ARCH" = arm64 ] && [ "$MACHO_RUN_PLATFORM" != ios ]; } || [ "$MACHO_RUN_ARCH" = arm64e ] || [ "$MACHO_RUN_ARCH" = x86_64 ] || [ "$MACHO_RUN_ARCH" = i386 ]; then
  TSUF=
  case $MACHO_RUN_PLATFORM in
    ios-sim)     SDKP=iPhoneSimulator;  MACHO_RUN_OS=ios;     MACHO_RUN_VER=15.0; LDP=ios-simulator; TSUF=-simulator;;
    tvos)        SDKP=AppleTVOS;        MACHO_RUN_OS=tvos;    MACHO_RUN_VER=15.0; LDP=tvos;;
    tvos-sim)    SDKP=AppleTVSimulator; MACHO_RUN_OS=tvos;    MACHO_RUN_VER=15.0; LDP=tvos-simulator; TSUF=-simulator;;
    watchos)     SDKP=WatchOS;          MACHO_RUN_OS=watchos; MACHO_RUN_VER=26.0; LDP=watchos;;
    watchos-sim) SDKP=WatchSimulator;   MACHO_RUN_OS=watchos; MACHO_RUN_VER=26.0; LDP=watchos-simulator; TSUF=-simulator;;
    xros)        SDKP=XROS;             MACHO_RUN_OS=xros;    MACHO_RUN_VER=1.0;  LDP=xros;;
    xros-sim)    SDKP=XRSimulator;      MACHO_RUN_OS=xros;    MACHO_RUN_VER=1.0;  LDP=xros-simulator; TSUF=-simulator;;
    macos)       SDKP=MacOSX;           MACHO_RUN_OS=macos;   MACHO_RUN_VER=12.0; LDP=macos;
                 [ "$MACHO_RUN_ARCH" = arm64 ] && MACHO_RUN_CPU=-mcpu=generic   # not apple-m1: the C library must run on ARMv8.0 (--native)
                 [ "$MACHO_RUN_ARCH" = i386 ] && MACHO_RUN_VER=10.12;;
    macabi)      SDKP=MacOSX;           MACHO_RUN_OS=ios;     MACHO_RUN_VER=15.0; LDP=mac-catalyst; TSUF=-macabi;;
    *) echo "env.sh: unknown MACHO_RUN_PLATFORM $MACHO_RUN_PLATFORM" >&2; return 2 2>/dev/null || exit 2;;
  esac
  export MACHO_RUN_VERSION_MIN=$MACHO_RUN_VER
  MACHO_RUN_LD_MIN="-platform_version $LDP"
  MACHO_RUN_TSUF=$TSUF; MACHO_RUN_TARGET=$MACHO_RUN_ARCH-apple-$MACHO_RUN_OS$MACHO_RUN_VER$TSUF
fi
# The SDK: the newest one in MACHO_RUN_SDK_DIR of the platform whose libSystem has the architecture.
if SDK_FOUND=$(python3 "$B/src/macho-runtime/tools/find-sdk.py" "$MACHO_RUN_SDK_DIR" "$SDKP" "$MACHO_RUN_ARCH"); then
  SDK=${SDK_FOUND%%$'\t'*}; SDK_VERSION=${SDK_FOUND#*$'\t'}
  [ -n "$LDP" ] && MACHO_RUN_LD_SDK=$SDK_VERSION
else
  SDK=$MACHO_RUN_SDK_DIR/no-$SDKP-SDK-for-$MACHO_RUN_ARCH
fi
export MACHO_RUN_CPU
export MACHO_RUN_OS MACHO_RUN_LD_MIN MACHO_RUN_LD_SDK MACHO_RUN_PLATFORM MACHO_RUN_TSUF
# MACHO_RUN_BUILD_DIR holds what is built (default build/).
RTS=${MACHO_RUN_BUILD_DIR:-$B/build}/macho-runtime
RT=$RTS/$MACHO_RUN_ARCH
[ "$MACHO_RUN_ARCH" = arm64 ] && [ "$MACHO_RUN_PLATFORM" != ios ] && RT=$RTS/arm64-$MACHO_RUN_PLATFORM
[ "$MACHO_RUN_ARCH" = x86_64 ] && [ "$MACHO_RUN_PLATFORM" != ios-sim ] && RT=$RTS/x86_64-$MACHO_RUN_PLATFORM
[ "$MACHO_RUN_ARCH" = arm64e ] && RT=$RTS/arm64e-macos
[ "$MACHO_RUN_ARCH" = i386 ] && RT=$RTS/i386-macos
if [ "$MACHO_RUN_ARCH" != armv7 ]; then
  export MACHO_RUN_TARGET=${MACHO_RUN_TARGET:-$MACHO_RUN_ARCH-apple-$MACHO_RUN_OS$MACHO_RUN_VER}
fi
export MACHO_RUN_ARCH
export TMPDIR=${MACHO_RUN_TMP:-$B/tmp}
mkdir -p "$TMPDIR"

# ld64: LD64=<path>; else ld64 of cctools-port in TMPDIR/cctools once it is built; else the ld of xcrun
# (OSXCross with the stable or latest flavor) if it is ld64 with TAPI support and MACHO_RUN_ARCH; else
# src/macho-runtime/build.sh builds ld64 into TMPDIR/cctools on its first run (ld64_build). lld (ld64.lld,
# the llvm flavor of OSXCross) cannot link static programs or 32-bit ARM, and Apple's ld-prime (Xcode's ld) is not used here.
ld64_usable() { # path; sets LD64_WHY when it is not usable
  local v
  v=$("$1" -v 2>&1)
  case $v in
    *lld*) LD64_WHY="is lld"; return 1;;
    *"PROJECT:ld64-"[0-9]*) ;;
    *) LD64_WHY="is not ld64"; return 1;;
  esac
  case $v in *"TAPI support using"*) ;; *) LD64_WHY="has no TAPI support (cannot read the .tbd stubs of the SDKs)"; return 1;; esac
  echo "$v" | grep "configured to support archs:" | grep -qw -- "$MACHO_RUN_ARCH" \
    || { LD64_WHY="does not support $MACHO_RUN_ARCH"; return 1; }
}
LIPO=$CLANG_DIR/llvm-lipo   # not lipo of cctools-port: ld64 may come from elsewhere
LD=$TMPDIR/cctools/bin/ld
if [ -n "${LD64:-}" ]; then
  ld64_usable "$LD64" || { echo "env.sh: LD64=$LD64 $LD64_WHY" >&2; return 1 2>/dev/null || exit 1; }
  LD=$LD64
elif [ ! -x "$LD" ] && XCRUN_LD=$(xcrun -f ld 2>/dev/null); then
  if ld64_usable "$XCRUN_LD"; then LD=$XCRUN_LD
  else echo "env.sh: the ld of xcrun ($XCRUN_LD) $LD64_WHY; ld64 is built into $TMPDIR/cctools" >&2; fi
fi

# V=0 hides the output of the builds and downloads (default 1).
CLONE_V=--progress; [ "${V:-1}" = 0 ] && CLONE_V=-q

# ld64_build: build libtapi and cctools-port into TMPDIR/cctools, as the stable flavor of OSXCross
# does. ld64 needs libtapi to read the .tbd stubs of the SDKs.
ld64_build() {
  local d=$TMPDIR/cctools j
  j=$(nproc 2>/dev/null || echo 4)
  echo "Building ld64 (libtapi 1300.6.5, cctools-port 986-ld64-711) into $d; log: $d.log" >&2
  rm -rf "$d"; mkdir -p "$d/src"
  (
    set -e
    git -c advice.detachedHead=false clone $CLONE_V --depth 1 --branch 1300.6.5 \
      https://github.com/tpoechtrager/apple-libtapi.git "$d/src/libtapi"
    git -c advice.detachedHead=false clone $CLONE_V --depth 1 --branch 986-ld64-711 \
      https://github.com/tpoechtrager/cctools-port.git "$d/src/cctools-port"
    cd "$d/src/libtapi"
    INSTALLPREFIX=$d JOBS=$j ./build.sh
    ./install.sh
    cd "$d/src/cctools-port/cctools"
    ./configure --prefix="$d" --with-libtapi="$d" --target=arm64-apple-darwin --program-prefix=
    make -j"$j" PROGRAM_PREFIX=
    make install PROGRAM_PREFIX=
  ) 2>&1 | if [ "${V:-1}" = 0 ]; then cat > "$d.log"; else tee "$d.log" >&2; fi
  [ "${PIPESTATUS[0]}" = 0 ] || { tail -20 "$d.log" >&2; echo "ld64_build: failed, see $d.log" >&2; return 1; }
  rm -rf "$d/src"
}

# dwarf_unwind: print the options with which Clang writes the DWARF unwind tables of every function. Clang 23 and later
# have dwarf-only for that. With "always", older versions write them next to the compact unwind info, but for arm64 only
# if a function of the file needs them, which force-dwarf-unwind.h adds.
dwarf_unwind() {
  if "$CLANG_DIR/clang" -target "$MACHO_RUN_ARCH-apple-$MACHO_RUN_OS$MACHO_RUN_VER" -femit-dwarf-unwind=dwarf-only \
    -x c -c /dev/null -o /dev/null 2>/dev/null; then
    echo "-femit-dwarf-unwind=dwarf-only"
    return
  fi
  case $MACHO_RUN_ARCH in
    arm64 | arm64e | arm64_32) echo "-femit-dwarf-unwind=always -include $B/src/macho-runtime/unwind/force-dwarf-unwind.h" ;;
    *) echo "-femit-dwarf-unwind=always" ;;
  esac
}

# clang_version: print the version of the Clang in CLANG_DIR.
clang_version() {
  local v
  v=$("$CLANG_DIR/clang" --version | sed -n 's/.*clang version \([0-9][0-9.]*\).*/\1/p' | head -1)
  [ -n "$v" ] || { echo "clang_version: cannot read the version of $CLANG_DIR/clang" >&2; return 1; }
  echo "$v"
}

# libcxx_version: print the LLVM version of libc++ and libc++abi: that of Clang, or 18.1.8 for Clang older than 18.
libcxx_version() {
  local v
  v=$(clang_version) || return 1
  [ "${v%%.*}" -ge 18 ] || v=18.1.8
  echo "$v"
}

# llvm_sources: set LLVM_SRC to the llvm-project checkout with compiler-rt and libunwind of the version of Clang, and
# LIBCXX_SRC to the one with libc++, libc++abi and libc (not fetched for armv6 and with LIBCXX=0). Fails for Clang older
# than 16.
llvm_sources() {
  local v cxx dirs="compiler-rt/lib/builtins libunwind"
  v=$(clang_version) || return 1
  [ "${v%%.*}" -ge 16 ] || { echo "the runtimes need Clang 16 or later, $CLANG_DIR/clang is $v" >&2; return 1; }
  LIBCXX_SRC=
  if [ "${LIBCXX:-1}" = 1 ] && [ "$MACHO_RUN_ARCH" != armv6 ]; then
    cxx=$(libcxx_version) || return 1
    # One call for one checkout: llvm_src clones an incomplete one again, with only the directories of the call.
    if [ "$cxx" = "$v" ]; then
      dirs="$dirs libcxx libcxxabi libc"
    else
      LIBCXX_SRC=$(llvm_src "$cxx" libcxx libcxxabi libc) || return 1
    fi
  fi
  # shellcheck disable=SC2086 # a list of directories
  LLVM_SRC=$(llvm_src "$v" $dirs) || return 1
  LIBCXX_SRC=${LIBCXX_SRC:-$LLVM_SRC}
}

# clang_compat_flags: print the options that Clang 18 and older need with the SDKs.
clang_compat_flags() {
  local macros os
  macros=$("$CLANG_DIR/clang" -target "$MACHO_RUN_ARCH-apple-$MACHO_RUN_OS$MACHO_RUN_VER$MACHO_RUN_TSUF" -dM -E -x c /dev/null)
  # Clang 16 does not define __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__, which the SDK 27 needs.
  case $macros in
    *" __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__ "*) ;;
    *)
      case $MACHO_RUN_OS in macos) os=MAC_OS_X ;; watchos) os=WATCH_OS ;; tvos) os=TV_OS ;; *) os=IPHONE_OS ;; esac
      echo "-D__ENVIRONMENT_OS_VERSION_MIN_REQUIRED__=__ENVIRONMENT_${os}_VERSION_MIN_REQUIRED__"
      ;;
  esac
  # Clang 18 and older do not define TARGET_OS_VISION, which old SDKs lack as well, and testing it is then an error.
  case $macros in *" TARGET_OS_VISION "*) ;; *) echo "-Wno-undef-prefix" ;; esac
}

# llvm_src <version> <dir>...: print the llvm-project checkout of a version with the
# given directories. The first call clones the release tag into TMPDIR, with only these directories.
# A clone whose checkout was interrupted has a .git but misses files, and sparse-checkout add does not
# bring them back: such a checkout is cloned again.
llvm_src() {
  local v=$1 d try
  shift
  d=$TMPDIR/llvm-project-$v
  for try in 1 2; do
    if [ ! -d "$d/.git" ]; then
      echo "Fetching $* of llvm-project $v into $d" >&2
      git -c advice.detachedHead=false clone $CLONE_V --depth 1 --filter=blob:none --sparse --branch "llvmorg-$v" \
        https://github.com/llvm/llvm-project.git "$d" >&2 \
        || { rm -rf "$d"; echo "llvm_src: cannot clone the tag llvmorg-$v of llvm-project" >&2; return 1; }
    fi
    if git -C "$d" sparse-checkout add "$@" >&2 && git -C "$d" diff --quiet HEAD -- "$@"; then
      echo "$d"
      return 0
    fi
    echo "llvm_src: $d is incomplete, removing it" >&2
    rm -rf "$d"
  done
  return 1
}
