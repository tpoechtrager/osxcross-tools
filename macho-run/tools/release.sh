#!/usr/bin/env bash
# Build release packages of macho-run on an x86_64 Linux PC. The programs are static (glibc of Debian 13, with
# Unicorn built in), except the lto-helper of the libLTO bridge. The packages unpack to /opt/macho-run.
# See docs/building/releases.md.
set -euo pipefail

B=$(cd "$(dirname "$0")/.." && pwd -P)
WORK=$B/build/release-work
CACHE=$B/tmp/release-cache
JOBS=${JOBS:-$(nproc)}

# Variants of src/macho-runtime/build-all.sh in the default packages. i386 uses the 10.13 SDK, the newest one with i386.
RUNTIMES_64="x86_64:macos arm64:macos arm64e:macos"
RUNTIMES_32="i386:macos"
DEFAULT_RUNTIMES="$RUNTIMES_64 $RUNTIMES_32"
# The optional libraries of these runtimes (OPTLIBS). The 10.13 SDK lacks CoreFoundation, which curl of all needs.
OPTLIBS_64=all
OPTLIBS_32="iconv"
. "$B/src/macho-runtime/optlibs/optlib-names.sh"

SDK_URL=https://github.com/tpoechtrager/osxcross-open-sdk/releases/download/bd79919
SDK_FILE=MacOSX26.5-open-sdk-bd79919.tar.xz
SDK_SHA=205951ac305a7f01bcc91f00850a4cc251f0cf540683558ef3b0fb40a8d41292
SDK_I386_FILE=MacOSX10.13-open-core-sdk-bd79919.tar.xz
SDK_I386_SHA=213b830a64c5b50c09125fbfba10b07bc1c2452aac9db2999302b039b14c9a11

DEBIAN=https://snapshot.debian.org/archive/debian/20261220T000000Z
debian_packages() { # Debian architecture; lines of SHA-256 and path
  case $1 in
  amd64) cat <<'PINS'
b59b0625cd1a791375d40dab23a4d5d3d0641e3d0a773501becdc3725b7f99cf pool/main/g/glibc/libc6_2.41-12+deb13u5_amd64.deb
858f4d477cc39324f3c6582cdebcf38928fb385bb17b40518c77a7dccd296428 pool/main/g/glibc/libc6-dev_2.41-12+deb13u5_amd64.deb
8b4848725a2705e5b1612f2135c44300716690ba762368ab87df127e9a5ed416 pool/main/l/linux/linux-libc-dev_6.12.117-1_all.deb
ca6f2d36d96b19b3eb71405b0b80134d8c89380b02204a2512e5c58ceb090628 pool/main/g/gcc-14/libgcc-14-dev_14.2.0-19_amd64.deb
4b962fac5f1af0bd8b1b3f97e0f47b9d8e9a79e88802143f00ebfbd78ad87a7b pool/main/g/gcc-14/libstdc++-14-dev_14.2.0-19_amd64.deb
PINS
    ;;
  i386) cat <<'PINS'
8b29b5d68814a9dd4cbc37e2ddbae7cef608e54083a369e6545d7fcca76e813b pool/main/g/glibc/libc6_2.41-12+deb13u5_i386.deb
e78c6c77e7752d62a7dddb50d0b634545f2e444d9165c53fc2e0b8abbebe0b65 pool/main/g/glibc/libc6-dev_2.41-12+deb13u5_i386.deb
8b4848725a2705e5b1612f2135c44300716690ba762368ab87df127e9a5ed416 pool/main/l/linux/linux-libc-dev_6.12.117-1_all.deb
d7e960c3c23fc017cb958ad7497bf1d2dce8a70fd6341614580c249cb5859265 pool/main/g/gcc-14/libgcc-14-dev_14.2.0-19_i386.deb
0a00995164a90062dda06b7169b22986f23c5e497805e513d6a82db84484dc43 pool/main/g/gcc-14/libstdc++-14-dev_14.2.0-19_i386.deb
PINS
    ;;
  arm64) cat <<'PINS'
0966fc3da1a26cc57647c68b5736f791b6e7eb498173a7993f63b6c89b4ed4f5 pool/main/g/glibc/libc6_2.41-12+deb13u5_arm64.deb
ff13ef61799ef4a9526a9e9568a8b91311f25f4211ea2ab1dd63028c000b0451 pool/main/g/glibc/libc6-dev_2.41-12+deb13u5_arm64.deb
8b4848725a2705e5b1612f2135c44300716690ba762368ab87df127e9a5ed416 pool/main/l/linux/linux-libc-dev_6.12.117-1_all.deb
64b8ebc7182a69aa9525df6eab5e7eb849b947e350d821549f8a8a3e9b19e5ba pool/main/g/gcc-14/libgcc-14-dev_14.2.0-19_arm64.deb
8760122d044cd8eb8c69426311d6b5ce7bb8f0f76e9cda1944d153ae878138f8 pool/main/g/gcc-14/libstdc++-14-dev_14.2.0-19_arm64.deb
PINS
    ;;
  armhf) cat <<'PINS'
2061abc005d078226a3be33e11e2e422f712827833eedd81fae55b203f792604 pool/main/g/glibc/libc6_2.41-12+deb13u5_armhf.deb
adcaa6b9a0b6d8be481b0005682690829c85e88c989daa9c5ecb86069416c404 pool/main/g/glibc/libc6-dev_2.41-12+deb13u5_armhf.deb
8b4848725a2705e5b1612f2135c44300716690ba762368ab87df127e9a5ed416 pool/main/l/linux/linux-libc-dev_6.12.117-1_all.deb
f74912d6d0bc28058471ae7ff98f45edd8d5f6612c903116e218e56d3abbb9d0 pool/main/g/gcc-14/libgcc-14-dev_14.2.0-19_armhf.deb
ee738474d840e719905280f62872a5da8c43b01b108b78a3ad10888f55f5cd46 pool/main/g/gcc-14/libstdc++-14-dev_14.2.0-19_armhf.deb
PINS
    ;;
  esac
}
# The license texts of glibc, GCC and libstdc++ (amd64 only, the texts are the same for all hosts).
debian_license_packages() {
  cat <<'PINS'
5b6825de4263824b78c4c51f6476414f3b4e89c2ab63e81dc8b9b5501e867cf6 pool/main/g/gcc-14/gcc-14-base_14.2.0-19_amd64.deb
f5a0546098f38bad5843380521781fe7214e5a283d3bed63f79c505545f262af pool/main/b/base-files/base-files_13.8+deb13u8_amd64.deb
PINS
}

usage() {
  cat <<'USAGE'
usage: tools/release.sh [options]

  --open-sdks DIR  open SDKs from DIR, such as out/ of osxcross-open-sdk, instead of the released ones
  --local-sdks     runtimes for every SDK in sdks/ instead of the open macOS SDK; do not publish these packages
  --hosts LIST     hosts of the packages, from x86_64,i386,arm64,armv7 (default all)
  --no-optlibs     runtimes without the optional libraries and Foundation; the files have -no-optlibs in their names
  --version V      version of the packages (default: the date of the last commit, YYYY.MM.DD)
  --formats LIST   from tar.xz,deb (default both)
  --output DIR     where the packages go (default build/release/)

JOBS=<num> limits the parallel jobs of the loader builds.
USAGE
  exit "${1:-2}"
}

die() {
  echo "release.sh: $*" >&2
  exit 1
}

step() { echo "== $*"; }

# run <log name> <command>...: the output goes to a log file, whose end is shown when the command fails.
run() {
  local log=$WORK/log/$1.log
  shift
  "$@" >"$log" 2>&1 || {
    tail -30 "$log" >&2
    die "failed, see $log"
  }
}

sha_of() { sha256sum "$1" | cut -d' ' -f1; }

fetch() { # url sha256 file
  [ -f "$3" ] && [ "$(sha_of "$3")" = "$2" ] && return 0
  step "Downloading ${1##*/}"
  curl -fsSL --retry 3 -o "$3.part" "$1" || die "cannot download $1"
  [ "$(sha_of "$3.part")" = "$2" ] || die "wrong SHA-256 of $1"
  mv "$3.part" "$3"
}

# unpack_debs <directory>: the packages on stdin, unpacked without root.
unpack_debs() {
  local dir=$1 sha path file id=
  local list
  list=$(cat)
  id=$(printf '%s\n' "$list" lib64 | sha256sum | cut -c1-12)
  [ "$(cat "$dir/.unpacked" 2>/dev/null)" = "$id" ] && return 0
  rm -rf "${dir:?}"
  mkdir -p "$dir"
  while read -r sha path; do
    file=$CACHE/${path##*/}
    fetch "$DEBIAN/$path" "$sha" "$file"
    ar p "$file" data.tar.xz | tar -xJf - -C "$dir"
  done <<<"$list"
  # The packages of Debian have usr/lib only.
  ln -s usr/lib "$dir/lib"
  [ ! -d "$dir/usr/lib64" ] || ln -s usr/lib64 "$dir/lib64" # the dynamic linker of x86_64
  echo "$id" >"$dir/.unpacked"
}

# ---- host properties -------------------------------------------------------------------------------------------------

host_info() { # host; sets DARCH TRIPLE GCCTRIPLE PROCESSOR MARCH MACHINE
  MARCH=
  case $1 in
    x86_64) DARCH=amd64 TRIPLE=x86_64-linux-gnu GCCTRIPLE=x86_64-linux-gnu PROCESSOR=x86_64 MACHINE="Advanced Micro Devices X86-64" ;;
    i386) DARCH=i386 TRIPLE=i386-linux-gnu GCCTRIPLE=i686-linux-gnu PROCESSOR=i386 MACHINE="Intel 80386" ;;
    arm64) DARCH=arm64 TRIPLE=aarch64-linux-gnu GCCTRIPLE=aarch64-linux-gnu PROCESSOR=aarch64 MACHINE=AArch64 ;;
    armv7) DARCH=armhf TRIPLE=arm-linux-gnueabihf GCCTRIPLE=arm-linux-gnueabihf PROCESSOR=arm MACHINE=ARM
      MARCH=-march=armv7-a ;;
    *) die "unknown host $1 (x86_64, i386, arm64, armv7)" ;;
  esac
}

# ---- loader and helpers ----------------------------------------------------------------------------------------------

write_compiler() { # file clang-program sysroot link-options
  cat >"$1" <<EOF
#!/bin/sh
exec '$2' --target=$TRIPLE $MARCH --sysroot='$3' --gcc-install-dir='$3/usr/lib/gcc/$GCCTRIPLE/14' -fuse-ld=lld $4 \\
  -ffile-prefix-map='$B'=macho-run -Wno-unused-command-line-argument "\$@"
EOF
  chmod +x "$1"
}

build_loader() { # host; sets LOADER
  host_info "$1"
  local sysroot=$WORK/sysroot/$1 bin dir
  step "Sysroot for $1"
  debian_packages "$DARCH" | unpack_debs "$sysroot"
  bin=$WORK/bin/$1
  mkdir -p "$bin"
  write_compiler "$bin/cc" "$(command -v clang)" "$sysroot" -static
  write_compiler "$bin/c++" "$(command -v clang++)" "$sysroot" -static
  write_compiler "$bin/c++-lto-helper" "$(command -v clang++)" "$sysroot" "-static-libstdc++ -static-libgcc"
  # A new directory when the compiler, the sysroot or Unicorn change; make sees changed sources itself.
  dir=$WORK/loader/$1-$({
    cat "$bin/cc" "$sysroot/.unpacked" "$B/src/loader/Makefile"
    clang --version
  } | sha256sum | cut -c1-12)
  step "Building the loader for $1 (log: build/release-work/log/loader-$1.log)"
  # The date of --version is that of the commit, like the times in the packages.
  SOURCE_DATE_EPOCH=$SOURCE_DATE run "loader-$1" make -C "$B/src/loader" -j"$JOBS" STATIC=1 CXX="$bin/c++" UC_CC="$bin/cc" UC_PROCESSOR="$PROCESSOR" \
    UC_JOBS="$JOBS" OUT="$dir" UC_BUILD="$dir/unicorn"
  LOADER=$dir/macho-run
}

fetch_unicorn() { # once, so that the builds of the hosts do not clone it at the same time
  step "Unicorn sources"
  run unicorn-src make -C "$B/src/loader" STATIC=1 ../../tmp/unicorn-src/CMakeLists.txt
}

build_native() {
  step "Helpers of --native"
  run native env NATIVE_OUT="$WORK/native" NATIVE_ARCHS="arm arm64 x86_64 i386" CC=clang LD=ld.lld "$B/src/native-runner/build.sh"
}

# ---- runtimes --------------------------------------------------------------------------------------------------------

# The newest archive in OPEN_SDKS that matches the pattern.
newest_open_sdk() { # pattern; sets FOUND
  local f
  FOUND=
  for f in "$OPEN_SDKS"/$1; do
    [ -f "$f" ] || continue
    if [ -z "$FOUND" ] || [ "$f" -nt "$FOUND" ]; then FOUND=$f; fi
  done
  [ -n "$FOUND" ] || die "no $1 in $OPEN_SDKS"
}

use_open_sdks() { # --open-sdks: replaces the released SDKs
  newest_open_sdk 'MacOSX26.*-open-sdk-*.tar.xz'
  SDK_FILE=${FOUND##*/} SDK_SHA=$(sha_of "$FOUND")
  newest_open_sdk 'MacOSX10.13-open-core-sdk-*.tar.xz'
  SDK_I386_FILE=${FOUND##*/} SDK_I386_SHA=$(sha_of "$FOUND")
}

open_sdk_dir() { # downloads (or takes from OPEN_SDKS) and unpacks the open SDKs; sets SDKDIR
  local files=("$SDK_FILE $SDK_SHA") f sha
  case " $DEFAULT_RUNTIMES " in *" i386:macos "*) files+=("$SDK_I386_FILE $SDK_I386_SHA") ;; esac
  SDKDIR=$WORK/sdk-open-$(printf '%s\n' "${files[@]}" | sha256sum | cut -c1-12)
  mkdir -p "$SDKDIR"
  for f in "${files[@]}"; do
    read -r f sha <<<"$f"
    if [ -n "$OPEN_SDKS" ]; then
      cp "$OPEN_SDKS/$f" "$CACHE/$f"
    else
      fetch "$SDK_URL/$f" "$sha" "$CACHE/$f"
    fi
    ln -sfn "$CACHE/$f" "$SDKDIR/$f"
  done
  step "Unpacking the open SDK"
  run sdk "$B/tools/unpack-sdks.sh" "$SDKDIR"
}

# Links to the entries of sdks/ in a directory of its own, so that unpacking does not change sdks/.
local_sdk_dir() { # sets SDKDIR
  SDKDIR=$WORK/sdk-local
  mkdir -p "$SDKDIR"
  find "$SDKDIR" -mindepth 1 -maxdepth 1 -type l -delete
  local e s name
  for e in "$B"/sdks/*; do
    [ -e "$e" ] || continue
    name=${e##*/}
    [ ! -e "$SDKDIR/$name" ] || rm -rf "${SDKDIR:?}/$name"
    ln -s "$e" "$SDKDIR/$name"
  done
  for s in "$B"/sdks/.unpacked.*; do
    [ -f "$s" ] && cp "$s" "$SDKDIR/"
  done
  # Remove what an earlier run unpacked from an archive that is gone.
  for s in "$SDKDIR"/.unpacked.*; do
    [ -f "$s" ] || continue
    [ -e "$SDKDIR/${s##*/.unpacked.}" ] && continue
    name=$(sed -n 2p "$s")
    case $name in '' | . | .. | */*) die "bad stamp $s" ;; esac
    [ -L "$SDKDIR/$name" ] || rm -rf "${SDKDIR:?}/$name"
    rm -f "$s"
  done
  step "Unpacking the SDKs of sdks/"
  run sdk "$B/tools/unpack-sdks.sh" "$SDKDIR"
}

# build_all <log name> <OPTLIBS, empty for CORE=1> <variants, empty for every one>
build_all() {
  # Without a list the runtimes get no optional library.
  local core=0
  [ -n "$2" ] || core=1
  # The ld64 of an earlier build in tmp/cctools may have an outdated RUNPATH.
  run "$1" env -u MACHO_RUN_ARCH -u MACHO_RUN_PLATFORM -u MACHO_RUN_CPU -u MACHO_RUN_VERSION_MIN -u MACHO_RUN_LDFLAGS -u OBJC \
    -u COREFOUNDATION -u LIBCXX -u LIBSTDCXX -u ZLIB -u SDKROOT -u MACOSX_DEPLOYMENT_TARGET \
    LD_LIBRARY_PATH="$B/tmp/cctools/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    MACHO_RUN_SDK_DIR="$SDKDIR" MACHO_RUN_BUILD_DIR="$RTDIR" V=1 CORE="$core" OPTLIBS="$2" MACHO_RUN_VARIANTS="$3" \
    "$B/src/macho-runtime/build-all.sh"
}

build_runtimes() { # open | local; sets RTDIR and RUNTIMES (directory names)
  RTDIR=$WORK/rt-$1
  if [ "$1" = open ]; then
    open_sdk_dir
  else
    local_sdk_dir
  fi
  mkdir -p "$RTDIR"
  step "Building the runtimes (logs: build/release-work/log/runtimes*.log)"
  if [ "$OPTIONAL" = 1 ]; then
    build_all runtimes "$OPTLIBS_64" "$RUNTIMES_64"
    build_all runtimes-i386 "$OPTLIBS_32" "$RUNTIMES_32"
    if [ "$1" = local ]; then
      # The other variants of build-all.sh, without optional libraries.
      local others
      # shellcheck disable=SC2086
      others=$(sed -n '/^VARIANTS="/,/"$/p' "$B/src/macho-runtime/build-all.sh" | tr -d '"' | sed 's/^VARIANTS=//' |
        tr ' ' '\n' | grep -vxF -f <(printf '%s\n' $DEFAULT_RUNTIMES) | tr '\n' ' ')
      build_all runtimes-others "" "$others"
    fi
  elif [ "$1" = open ]; then
    build_all runtimes "" "$DEFAULT_RUNTIMES"
  else
    build_all runtimes "" ""
  fi
  select_runtimes "$1"
  [ "$OPTIONAL" = 0 ] || check_optlibs
  step "Runtimes: $RUNTIMES"
}

optlib_files() { # library; prints its files in the runtime directory
  case $1 in
    iconv) echo libiconv.2.dylib ;;
    ncurses) echo libncurses.5.4.dylib libform.5.4.dylib libmenu.5.4.dylib libpanel.5.4.dylib ;;
    edit) echo libedit.3.dylib ;;
    bz2) echo libbz2.1.0.dylib ;;
    lzma) echo liblzma.5.dylib ;;
    expat) echo libexpat.1.dylib ;;
    ffi) echo libffi.dylib ;;
    sqlite3) echo libsqlite3.dylib ;;
    xml2) echo libxml2.2.dylib ;;
    curl) echo libcurl.4.dylib ;;
    security) echo security-runtime Security ;;
    foundation) echo foundation-runtime Foundation CoreFoundation ;;
    *) die "release.sh does not know the files of the optional library $1" ;;
  esac
}

# build-optlibs.sh skips what an SDK has no stub or headers for: in a package, only the known gaps may be missing.
check_optlibs() {
  local v name list lib files f why
  for v in $DEFAULT_RUNTIMES; do
    name=${v%%:*}-${v#*:}
    case " $RUNTIMES " in *" $name "*) ;; *) continue ;; esac # --local-sdks without this SDK
    case " $RUNTIMES_32 " in *" $v "*) list=$OPTLIBS_32 ;; *) list=$OPTLIBS_64 ;; esac
    for lib in $(optlib_list "$list"); do
      case $name:$lib in
        arm64e-macos:ffi) continue ;;        # its closures fail an authentication
        arm64e-macos:foundation) continue ;; # built for x86_64 and arm64 only
      esac
      files=$(optlib_files "$lib")
      for f in $files; do
        [ -f "$RTDIR/macho-runtime/$name/$f" ] && continue
        why=$(cat "$RTDIR/macho-runtime/$name/$lib.skipped" 2>/dev/null) || why=
        die "the runtime $name lacks $f of the optional library $lib${why:+: $why}"
      done
    done
  done
}

# Only runtimes of this configuration: for the open SDK those of DEFAULT_RUNTIMES, else every one that was built
# with an SDK that is still there. The others can be left over from an earlier run.
select_runtimes() { # open | local
  local v name sdk
  RUNTIMES=
  if [ "$1" = open ]; then
    for v in $DEFAULT_RUNTIMES; do
      case $v in
        arm64e:macos) name=arm64e-macos ;;
        i386:macos) name=i386-macos ;;
        *) name=${v%%:*}-${v#*:} ;;
      esac
      sdk=$(sed -n 's/^sdk=//p' "$RTDIR/macho-runtime/$name.config" 2>/dev/null) || sdk=
      case $sdk in "$SDKDIR"/*) ;; *) die "the runtime $name was not built with the open SDK" ;; esac
      RUNTIMES="$RUNTIMES $name"
    done
  else
    for v in "$RTDIR"/macho-runtime/*.config; do
      [ -f "$v" ] || continue
      sdk=$(sed -n 's/^sdk=//p' "$v")
      case $sdk in "$SDKDIR"/*) [ -d "$sdk" ] || continue ;; *) continue ;; esac
      name=${v##*/}
      RUNTIMES="$RUNTIMES ${name%.config}"
    done
  fi
  RUNTIMES=${RUNTIMES# }
  [ -n "$RUNTIMES" ] || die "no runtime was built (is there an SDK?)"
}

# ---- libLTO bridge ---------------------------------------------------------------------------------------------------

# lto-helper is not static: it loads the libLTO.so of the system, which needs the C library of the system.
build_lto_bridge() { # host, after build_loader; sets LTODIR
  LTODIR=$WORK/lto-bridge/$1
  step "Building the libLTO bridge for $1"
  run "lto-bridge-$1" env -u MACHO_RUN_ARCH -u MACHO_RUN_PLATFORM -u MACHO_RUN_VERSION_MIN -u SDKROOT -u MACOSX_DEPLOYMENT_TARGET \
    LD_LIBRARY_PATH="$B/tmp/cctools/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" MACHO_RUN_SDK_DIR="$SDKDIR" \
    CXX="$WORK/bin/$1/c++-lto-helper" LTO_OUT="$LTODIR" LTO_ARCHS="x86_64 arm64" "$B/src/lto-bridge/build.sh"
}

# ---- package content -------------------------------------------------------------------------------------------------

stage_runtimes() { # package directory
  local r src dst f
  for r in $RUNTIMES; do
    src=$RTDIR/macho-runtime/$r dst=$1/build/macho-runtime/$r
    mkdir -p "$dst"
    # The dylibs, frameworks and marker files are at the top; the directories hold sources and objects.
    for f in "$src"/*; do
      [ -f "$f" ] || continue
      case $f in *.o | *.a | *.err | *.skipped) continue ;; esac
      cp -Pp "$f" "$dst/" # the other names of the optional libraries are symlinks
    done
  done
}

# The license texts that the runtime builds collected, of every runtime into one directory.
stage_optlib_licenses() { # directory
  local r src
  for r in $RUNTIMES; do
    src=$RTDIR/macho-runtime/$r/licenses
    [ ! -d "$src" ] || cp -Rp "$src/." "$1/"
  done
  rm -f "$1/sources.txt" # in SOURCES
  # The changes to the LGPL library Foundation and to CoreFoundation.
  if [ -d "$1/foundation" ]; then
    mkdir -p "$1/foundation/patches"
    cp "$B"/src/macho-runtime/optlibs/foundation/*.patch "$1/foundation/patches/"
  fi
}

# The LLVM version of libc++ in the runtimes (see env.sh).
libcxx_llvm_version() { bash -c '. "$1/env.sh" >/dev/null && libcxx_version' _ "$B"; }

stage_licenses() { # directory
  local d=$1 lic=$WORK/sysroot/licenses llvm cxx rt
  local llvm_version
  llvm_version=$(clang --version | sed -n 's/.*clang version \([0-9][0-9.]*\).*/\1/p' | head -1)
  llvm=$B/tmp/llvm-project-$llvm_version
  cxx=$B/tmp/llvm-project-$(libcxx_llvm_version)
  rt=$B/src/macho-runtime
  mkdir -p "$d/unicorn" "$d/glibc" "$d/libstdc++" "$d/runtime"
  cp "$B/COPYING" "$d/GPL-2.0-macho-run"
  cp "$B"/tmp/unicorn-src/COPYING* "$d/unicorn/"
  cp "$WORK/sysroot/$2/usr/share/doc/libc6/copyright" "$d/glibc/copyright"
  cp "$lic/usr/share/common-licenses/LGPL-2.1" "$d/glibc/"
  cp "$lic/usr/share/doc/gcc-14-base/copyright" "$d/libstdc++/copyright"
  cp "$lic/usr/share/common-licenses/GPL-3" "$d/libstdc++/"
  cp "$rt/LICENSE" "$d/runtime/MIT-macho-run-runtime"
  cp "$rt/libc/libm/COPYRIGHT-musl" "$d/runtime/musl-libm"
  cp "$rt/libc/regex/COPYRIGHT-musl" "$d/runtime/musl-regex"
  cp "$rt/dispatch/libdispatch/LICENSE" "$d/runtime/libdispatch"
  cp "$rt/corefoundation/LICENSE-swift-corelibs-foundation" "$rt/corefoundation/LICENSE-swift-foundation-icu" \
    "$d/runtime/"
  local p
  for p in compiler-rt libunwind; do
    cp "$llvm/$p/LICENSE.TXT" "$d/runtime/llvm-$p"
  done
  for p in libcxx libcxxabi libc; do
    cp "$cxx/$p/LICENSE.TXT" "$d/runtime/llvm-$p"
  done
  if has_libstdcxx; then
    cp "$B/COPYING" "$d/runtime/GPL-2.0-libstdc++"
    # The notice of its files, with the exception for libraries.
    sed -n '3,/^$/p' "$B/tmp/libstdcxx-$(libstdcxx_version)/src/string-inst.cc" >"$d/runtime/libstdc++-exception"
  fi
  # zlib.h starts with its license; the tar file has no other copy.
  sed -n '1,/\*\//p' "$B/tmp/zlib-$(zlib_version)/zlib.h" >"$d/runtime/zlib"
  # The BSD licenses require the notices of the sources with the binaries.
  "$B/tools/source-notices.sh" "$rt" >"$d/runtime/source-notices"
  stage_optlib_licenses "$d"
}

libstdcxx_version() { sed -n 's/^CXV=//p' "$B/src/macho-runtime/libstdcxx/build-libstdcxx.sh"; }

has_libstdcxx() { # does a runtime have Apple's libstdc++?
  local r
  for r in $RUNTIMES; do
    [ ! -f "$RTDIR/macho-runtime/$r/libstdc++.6.dylib" ] || return 0
  done
  return 1
}

zlib_version() { sed -n 's/^ZV=//p' "$B/src/macho-runtime/usrlib/build-zlib.sh"; }

stage_sources_file() { # file host
  local scf llvm_version
  scf=$(sed -n 's/^SCFV=//p' "$B/src/macho-runtime/corefoundation/build-corefoundation.sh")
  llvm_version=$(clang --version | sed -n 's/.*clang version \([0-9][0-9.]*\).*/\1/p' | head -1)
  host_info "$2"
  {
    echo "macho-run $VERSION for Linux $2"
    echo
    echo "macho-run: commit $COMMIT of osxcross-tools (directory macho-run)"
    echo "Unicorn: https://github.com/unicorn-engine/unicorn, commit $(git -C "$B/tmp/unicorn-src" rev-parse HEAD)"
    echo "Compiler: $(clang --version | head -1)"
    echo "Statically linked libraries, from Debian 13 ($DEBIAN):"
    debian_packages "$DARCH" | while read -r _ path; do echo "  $path"; done
    echo "The sources of these packages are in the same snapshot."
    echo
    echo "Runtime ($RUNTIMES):"
    echo "  compiler-rt, libunwind: https://github.com/llvm/llvm-project, tag llvmorg-$llvm_version"
    echo "  libc++: https://github.com/llvm/llvm-project, tag llvmorg-$(libcxx_llvm_version)"
    ! has_libstdcxx ||
      echo "  Apple's libstdc++: https://github.com/apple-oss-distributions/libstdcxx, tag libstdcxx-$(libstdcxx_version)"
    case " $RUNTIMES " in *" armv6 "*) echo "  libstdc++ of armv6: also tag libstdcxx-39" ;; esac
    echo "  zlib: https://zlib.net/fossils/zlib-$(zlib_version).tar.gz"
    echo "  CoreFoundation: https://github.com/swiftlang/swift-corelibs-foundation, tag swift-$scf-RELEASE"
    if [ "$SDKS" = open ]; then
      local from=$SDK_URL/
      [ -z "$OPEN_SDKS" ] || from="built from https://github.com/tpoechtrager/osxcross-open-sdk, "
      echo "  SDK: $from$SDK_FILE (SHA-256 $SDK_SHA)"
      case " $DEFAULT_RUNTIMES " in *" i386:macos "*) echo "  SDK for i386: $from$SDK_I386_FILE (SHA-256 $SDK_I386_SHA)" ;; esac
    else
      echo "  SDKs: Apple SDKs of the build machine"
    fi
    echo
    stage_optlib_sources
  } >"$1"
}

stage_optlib_sources() {
  if [ "$OPTIONAL" = 0 ]; then
    echo "Optional libraries and Foundation: none (--no-optlibs)"
    return
  fi
  local r list=() _ sum url
  for r in $RUNTIMES; do
    [ ! -f "$RTDIR/macho-runtime/$r/licenses/sources.txt" ] || list+=("$RTDIR/macho-runtime/$r/licenses/sources.txt")
  done
  cat <<'EOF'
Optional libraries: all of them for x86_64 and arm64, all but libffi and Foundation for arm64e, iconv only for i386.
libiconv.2 is part of macho-run. libcurl.4 and Security contain LibreSSL (licenses/libressl). The other sources, with
their SHA-256:
EOF
  cat "${list[@]}" | LC_ALL=C sort -u | while read -r _ sum url; do
    echo "  $url"
    echo "    $sum"
  done
  cat <<'EOF'
macho-run changes some of them while it builds them: see src/macho-runtime/optlibs/<name>.sh, optlibs/*.c and
optlibs/foundation/ at the commit of macho-run above. The build of Foundation leaves out the files with a GPL notice.

Foundation (LGPL-2.1) and CoreFoundation are files of their own, build/macho-runtime/<x86_64 or arm64>-macos/
{Foundation,CoreFoundation}, and can be replaced. To rebuild them, check out that commit of macho-run, put the SDK
above into macho-run/sdks/ and run "make rt OPTLIBS=foundation". Changes to the sources go into a file
src/macho-runtime/optlibs/foundation/foundation-<name>.patch or corefoundation-<name>.patch, which the build applies.
EOF
}

stage_package() { # host; sets STAGE
  STAGE=$WORK/stage/$1
  rm -rf "${STAGE:?}"
  local p=$STAGE/macho-run
  mkdir -p "$p/build/loader" "$p/build/native-runner" "$p/build/lto-bridge" "$p/tools"
  cp "$LOADER" "$p/build/loader/macho-run"
  llvm-strip "$p/build/loader/macho-run"
  cp "$WORK"/native/{arm,arm64,x86_64,i386} "$p/build/native-runner/"
  cp "$LTODIR/libLTO.dylib" "$LTODIR/lto-helper" "$p/build/lto-bridge/"
  llvm-strip "$p/build/lto-bridge/lto-helper"
  ln -s build/loader/macho-run "$p/macho-run"
  ln -s build/loader/macho-run "$p/macho-binfmt"
  cp "$B/tools/binfmt.sh" "$p/tools/"
  cp "$B/README.md" "$p/"
  cp -R "$B/docs" "$p/"
  stage_runtimes "$p"
  stage_licenses "$p/licenses" "$1"
  stage_sources_file "$p/SOURCES" "$1"
  if [ "$SDKS" = local ]; then
    echo "The runtimes in this package were built with Apple's SDKs. Do not publish this package." >"$p/LOCAL-SDKS.txt"
  fi
  chmod -R u=rwX,go=rX "$p"
}

check_package() { # host
  local p=$STAGE/macho-run f out
  host_info "$1"
  for f in "$p/build/loader/macho-run" "$p"/build/native-runner/*; do
    out=$(llvm-readelf -l -d "$f")
    case $out in *INTERP* | *NEEDED*) die "$f is not static" ;; esac
  done
  for f in "$p/build/loader/macho-run" "$p/build/lto-bridge/lto-helper"; do
    out=$(llvm-readelf -h "$f")
    case $out in *"$MACHINE"*) ;; *) die "$f has the wrong architecture" ;; esac
  done
  out=$(llvm-readelf -d "$p/build/lto-bridge/lto-helper" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' |
    grep -v -e '^libc\.so\.' -e '^libm\.so\.' -e '^ld-linux' || true)
  [ -z "$out" ] || die "lto-helper of $1 needs $out"
  grep -qF "${COMMIT%% *}" "$p/build/loader/macho-run" || die "the loader of $1 lacks the commit (--version)"
  out=$(grep -rlF -e "$B" -e "$HOME" "$p" || true)
  [ -z "$out" ] || die "paths of this machine in: $out"
  if [ "$SDKS" = open ]; then
    out=$(find "$p" \( -name '*.tbd' -o -name '*.sdk' -o -name '*.h' \))
    [ -z "$out" ] || die "SDK files in the package: $out"
  fi
}

# ---- formats ---------------------------------------------------------------------------------------------------------

# Same owner, order and time of every entry, whoever builds the package.
tar_xz() { # output-file directory entry...
  local out=$1 dir=$2
  shift 2
  tar -C "$dir" --owner=0 --group=0 --numeric-owner --sort=name --mtime="@$SOURCE_DATE" -cf - "$@" |
    xz -T"$JOBS" -9 >"$out"
}

make_tar_xz() { # host output-file
  tar_xz "$2" "$STAGE" macho-run
}

make_deb() { # host output-file
  local d=$WORK/deb/$1 size
  host_info "$1"
  rm -rf "${d:?}"
  mkdir -p "$d/data/opt" "$d/data/usr/bin" "$d/control"
  cp -a "$STAGE/macho-run" "$d/data/opt/"
  ln -s /opt/macho-run/build/loader/macho-run "$d/data/usr/bin/macho-run"
  size=$(du -sk "$d/data" | cut -f1)
  cat >"$d/control/control" <<EOF
Package: macho-run
Version: $VERSION
Architecture: $DARCH
Maintainer: Thomas Pöchtrager
Installed-Size: $size
Section: devel
Priority: optional
Description: run Mach-O command-line programs on Linux
 Runs macOS programs natively or under the Unicorn CPU emulator.
EOF
  echo 2.0 >"$d/debian-binary"
  tar_xz "$d/control.tar.xz" "$d/control" ./control
  tar_xz "$d/data.tar.xz" "$d/data" ./opt ./usr
  rm -f "$2"
  (cd "$d" && ar qcDS "$2" debian-binary control.tar.xz data.tar.xz)
}

# ---- main ------------------------------------------------------------------------------------------------------------

SDKS=open
OPTIONAL=1
OPEN_SDKS=
HOSTS="x86_64 i386 arm64 armv7"
FORMATS="tar.xz deb"
VERSION=
OUTPUT=$B/build/release
while [ $# -gt 0 ]; do
  case $1 in
    --open-sdks) OPEN_SDKS=${2?}; shift ;;
    --local-sdks) SDKS=local ;;
    --no-optlibs) OPTIONAL=0 ;;
    --hosts) HOSTS=${2?}; HOSTS=${HOSTS//,/ }; shift ;;
    --version) VERSION=${2?}; shift ;;
    --formats) FORMATS=${2?}; FORMATS=${FORMATS//,/ }; shift ;;
    --output) OUTPUT=${2?}; shift ;;
    -h | --help) usage 0 ;;
    *) usage ;;
  esac
  shift
done
[ -z "$OPEN_SDKS" ] || [ "$SDKS" = open ] || die "--open-sdks and --local-sdks exclude each other"
for h in $HOSTS; do host_info "$h"; done
for f in $FORMATS; do case $f in tar.xz | deb) ;; *) die "unknown format $f (tar.xz, deb)" ;; esac; done

[ "$(uname -s)-$(uname -m)" = Linux-x86_64 ] || die "runs on x86_64 Linux only"
for t in clang clang++ ld.lld llvm-readelf llvm-strip cmake make git curl ar tar xz python3 sha256sum; do
  command -v "$t" >/dev/null || die "$t is not installed"
done
[[ $(tar --version) == *"GNU tar"* ]] || die "GNU tar is needed"

COMMIT=$(git -C "$B" rev-parse HEAD)
[ -z "$(git -C "$B" status --porcelain -- .)" ] || {
  echo "release.sh: warning: the sources have changes that are not committed" >&2
  COMMIT="$COMMIT with local changes"
}
SOURCE_DATE=$(git -C "$B" log -1 --format=%ct)
[ -n "$VERSION" ] || VERSION=$(git -C "$B" log -1 --date=format:%Y.%m.%d --format=%cd)
case $VERSION in *[!0-9A-Za-z.+~]* | [!0-9]* | '') die "bad version '$VERSION' (digit first, then letters, digits, . + ~)" ;; esac

mkdir -p "$WORK/log" "$CACHE" "$OUTPUT"
if [ -n "$OPEN_SDKS" ]; then
  OPEN_SDKS=$(cd "$OPEN_SDKS" && pwd -P)
  use_open_sdks
fi
OUTPUT=$(cd "$OUTPUT" && pwd -P)
suffix=
[ "$SDKS" = local ] && suffix=-local-sdks
[ "$OPTIONAL" = 1 ] || suffix=$suffix-no-optlibs

fetch_unicorn
build_native
build_runtimes "$SDKS"
step "License texts of Debian"
debian_license_packages | unpack_debs "$WORK/sysroot/licenses"

made=()
for h in $HOSTS; do
  build_loader "$h"
  build_lto_bridge "$h"
  step "Packaging for $h"
  stage_package "$h"
  check_package "$h"
  for f in $FORMATS; do
    name=macho-run-$VERSION-linux-$h$suffix.$f
    "make_${f//./_}" "$h" "$OUTPUT/$name"
    made+=("$name")
  done
done

sums=SHA256SUMS$suffix
(cd "$OUTPUT" && sha256sum "${made[@]}" >"$sums")

step "Packages in $OUTPUT:"
(cd "$OUTPUT" && stat -c '%10s  %n' "${made[@]}" && echo && cat "$sums")

if [ "$SDKS" = local ]; then
  cat <<'WARNING'

WARNING: do not publish these packages. Their runtimes were built with Apple's SDKs.
WARNING
fi
