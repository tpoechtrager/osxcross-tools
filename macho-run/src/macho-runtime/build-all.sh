#!/usr/bin/env bash
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Build the runtime (build/macho-runtime/<variant>) of every architecture and platform whose SDK is in MACHO_RUN_SDK_DIR (default
# sdks/). A runtime is built again when a file of src/macho-runtime/ or env.sh is newer than its libc.a, or when its
# configuration (config.sh) is not that of its last complete build, or when a library that the last build left out can
# be built now (retry_possible). The others are skipped. The variants run one
# after the other: build.sh compiles in parallel itself, and its first run fetches compiler-rt and builds ld64 into
# tmp/, which two runs at once must not do.
#   src/macho-runtime/build-all.sh [-f]     -f: build every variant again; V=0 hides the commands
# MACHO_RUN_VARIANTS limits the variants ("x86_64:macos arm64:macos"). With MACHO_RUN_BUILD_DIR (see env.sh) the runtimes and
# the logs go there.
cd "$(dirname "$0")/../.." || exit 1
force=0
[ "$1" = -f ] && force=1
VARIANTS="armv6 armv7 armv7s armv7k arm64_32
arm64:ios arm64:ios-sim arm64:tvos arm64:tvos-sim arm64:watchos arm64:watchos-sim arm64:xros arm64:xros-sim
arm64:macabi arm64:macos arm64e:macos
x86_64:ios-sim x86_64:tvos-sim x86_64:watchos-sim x86_64:xros-sim x86_64:macabi x86_64:macos
i386:macos"
VARIANTS=${MACHO_RUN_VARIANTS:-$VARIANTS}
logs=${MACHO_RUN_BUILD_DIR:+$MACHO_RUN_BUILD_DIR/logs}
logs=${logs:-tmp}
mkdir -p tmp "$logs"
# A bad value of CORE or OPTLIBS stops before anything is built.
. src/macho-runtime/optlibs/optlib-names.sh
optlib_options || exit 1
. src/macho-runtime/fetch.sh
archives=${MACHO_RUN_TMP:-tmp}/optlibs/archives
nofetch=" "
# retry_possible <runtime directory>: whether what made its last build leave a library out is gone: the missing
# host programs are there now, or the download works.
retry_possible() {
  local lib retry reason p f sum urls missing
  [ -f "$1.skipped" ] || return 1
  while IFS=$'\t' read -r lib retry reason; do
    case $retry in
      program:*)
        missing=
        for p in ${retry#program:}; do
          command -v "$p" >/dev/null 2>&1 || missing=1
        done
        [ -n "$missing" ] || return 0
        ;;
      fetch:*)
        read -r f sum urls <<<"${retry#fetch:}"
        case $nofetch in *" $f "*) continue ;; esac
        mkdir -p "$archives"
        # shellcheck disable=SC2086 # a list of URLs
        fetch_archive "$archives/$f" "$sum" $urls && return 0
        nofetch="$nofetch$f "
        ;;
    esac
  done <"$1.skipped"
  return 1
}
# The first build fetches compiler-rt and libunwind and builds ld64, which takes several minutes. Do it
# here, with a message on the terminal, not hidden in the log of the first variant.
MACHO_RUN_ARCH=armv7 bash -c '. ./env.sh >/dev/null && llvm_sources &&
  { [ -x "$LD" ] || ld64_build; }' || exit 1
built=
skipped=
nocatalyst=
notarget=
failed=
leftout=
# clang_can_build <architecture> <platform>: whether Clang was built with the target, for arm64e, whether it can sign
# pointers (since Clang 21), and for visionOS, whether it knows the platform.
clang_can_build() {
  local code='int main;'
  [[ $2 != xros* ]] || code='#ifndef __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__
#error
#endif
int main;'
  [ "$1" != arm64e ] || code='#if __has_feature(ptrauth_intrinsics)
int main;
#else
#error
#endif'
  local os=macos12
  [[ $2 != xros* ]] || os=xros1.0
  MACHO_RUN_ARCH=$1 bash -c '. ./env.sh >/dev/null && echo "$1" | "$CLANG_DIR/clang" -target "$MACHO_RUN_ARCH-apple-$2" -x c -c - -o /dev/null' _ "$code" "$os" 2>/dev/null
}
# add_leftout <name> <runtime directory>: collect the libraries that the build of the runtime left out.
add_leftout() {
  local lib retry reason
  [ -f "$2.skipped" ] || return 0
  while IFS=$'\t' read -r lib retry reason; do
    leftout="$leftout$1"$'\t'"$lib"$'\t'"$reason"$'\n'
  done <"$2.skipped"
}
for v in $VARIANTS; do
  a=${v%%:*}
  p=
  [ "$v" != "$a" ] && p=${v#*:}
  # env.sh names the runtime directory and the SDK of the variant.
  info=$(MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$p bash -c '. ./env.sh >/dev/null && printf "%s\t%s" "$RT" "$SDK"') &&
    config=$(MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$p bash -c '. ./env.sh >/dev/null && . "$B/src/macho-runtime/config.sh" && runtime_config') || {
    failed="$failed $v"
    continue
  }
  rt=${info%%$'\t'*}
  sdk=${info#*$'\t'}
  name=$(basename "$rt")
  if [ ! -d "$sdk" ]; then
    skipped="$skipped $name"
    continue
  fi
  # A macOS SDK without Mac Catalyst (the open source SDK) has no maccatalyst targets in its .tbd files,
  # and ld64 cannot link the runtime against them.
  if [ "$p" = macabi ] && ! grep -q maccatalyst "$sdk/usr/lib/libSystem.tbd" 2>/dev/null; then
    nocatalyst="$nocatalyst $name"
    continue
  fi
  if ! clang_can_build "$a" "$p"; then
    notarget="$notarget $name"
    continue
  fi
  if [ $force = 0 ] && [ -f "$rt/libc.a" ] &&
    [ -z "$(find src/macho-runtime -type f ! -name build-all.sh -newer "$rt/libc.a" -print -quit)" ] &&
    [ ! env.sh -nt "$rt/libc.a" ] && [ "$(cat "$rt.config" 2>/dev/null)" = "$config" ] && ! retry_possible "$rt"; then
    add_leftout "$name" "$rt"
    continue
  fi
  # V=0: the output of build.sh goes only to tmp/<name>.log, not to the terminal.
  t0=$SECONDS
  echo "Building the runtime $name ($rt, log: $logs/$name.log)"
  if [ "${V:-1}" = 0 ]; then
    MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$p src/macho-runtime/build.sh >"$logs/$name.log" 2>&1
  else
    MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$p src/macho-runtime/build.sh 2>&1 | tee "$logs/$name.log"
  fi
  if [ "${PIPESTATUS[0]}" = 0 ]; then
    echo "Runtime $name: OK ($((SECONDS - t0)) s)"
    built="$built $name"
    add_leftout "$name" "$rt"
  else
    echo "Runtime $name: ERROR, see $logs/$name.log" >&2
    failed="$failed $name"
  fi
done
[ -n "$built" ] && echo "Runtimes built:$built"
[ -n "$skipped" ] && echo "Runtimes without an SDK, skipped:$skipped"
[ -n "$nocatalyst" ] && echo "Runtimes without Mac Catalyst in the SDK, skipped:$nocatalyst"
[ -n "$notarget" ] && echo "Runtimes that $(command -v clang) cannot build, skipped:$notarget"
if [ -n "$leftout" ]; then
  {
    echo "WARNING: libraries left out of the runtimes:"
    printf '%s' "$leftout" | awk -F '\t' '{ k = $2 ": " $3; if (!(k in r)) o[++n] = k; r[k] = r[k] (r[k] == "" ? "" : ", ") $1 }
      END { for (i = 1; i <= n; i++) print "  " o[i] " (" r[o[i]] ")" }'
    echo "make rt tries a failed download or a missing host program again; make rt-all builds everything again."
  } >&2
fi
if [ -n "$failed" ]; then
  echo "Runtimes FAILED:$failed (see $logs/<name>.log)" >&2
  exit 1
fi
exit 0
