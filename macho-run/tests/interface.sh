#!/usr/bin/env bash
# The interface number of the loader, the native helpers and the runtime (src/macho-runtime/include/mrun-interface.h):
# parts that match run, and a part with another number or without one ends the run with a message. A static and a
# dynamically linked program per architecture that the host runs natively. Run: tests/interface.sh. Needs the helpers
# and the runtimes. INTERFACE_PREBUILT=1 runs the programs that an earlier run built into INTERFACE_OUT, on a host
# without SDK and ld64.
# Each build below names its architecture. Without one here, env.sh would export the target triple of the host.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-armv7}
. "$(dirname "$0")/../env.sh"
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # of dynarmic, not that of the user
OUT=${INTERFACE_OUT:-$TMPDIR/interface}; T=$OUT/tree
case $(uname -s)-$(uname -m) in
  Linux-x86_64) ARCHS="x86_64 i386" ;;
  Linux-aarch64) ARCHS="arm64 armv7" ;;
  *) echo "interface: skipped, no native mode on this host"; exit 0 ;;
esac
mkdir -p "$OUT"

if [ "${INTERFACE_PREBUILT:-0}" != 1 ]; then
  ready=
  for a in $ARCHS; do
    if why=$("$B/tests/have-runtime.sh" "$a"); then ready="$ready $a"; else echo "interface: $a skipped, $why"; fi
  done
  ARCHS=$ready
  [ -n "$ARCHS" ] || exit 0
  echo 'int main(void) { return 42; }' > "$OUT/main.c"
  for a in $ARCHS; do
    case $a in x86_64) platform=ios-sim ;; i386) platform=macos ;; *) platform=ios ;; esac
    flags=; case $a in i386 | armv7) flags="-pagezero_size 0x10000" ;; esac
    env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$platform "$B/tests/clang-ref" -w -O2 -c "$OUT/main.c" \
      -o "$OUT/$a.o" &&
      env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$platform MACHO_RUN_LDFLAGS="$flags" \
        "$B/tests/link-static" -o "$OUT/$a-static" "$OUT/$a.o" &&
      MACHO_RUN_ARCH=$a MACHO_RUN_PLATFORM=$platform "$B/tests/clang-ref" -w -O2 -fuse-ld="$LD" $([ -z "$flags" ] || echo -Wl,-pagezero_size,0x10000) \
        "$OUT/main.c" -o "$OUT/$a-dynamic" || { echo "interface: cannot build the $a programs"; exit 1; }
  done
fi

# A copy of the macho-run directory whose helpers and runtimes can be altered.
tree() {
  rm -rf "${T:?}"
  mkdir -p "$T/build/loader" "$T/build/native-runner"
  cp "$B/build/loader/macho-run" "$T/build/loader/"
  cp "$B"/build/native-runner/* "$T/build/native-runner/"
  local d
  for d in "$B"/build/macho-runtime/*/; do
    [ -f "$d/libsystem" ] || continue
    d=$(basename "$d")
    mkdir -p "$T/build/macho-runtime/$d"
    cp "$B/build/macho-runtime/$d/libsystem" "$T/build/macho-runtime/$d/"
  done
}

# alter <file> <text> <offset from it> <bytes>
alter() {
  local at found=0
  for at in $(LC_ALL=C grep -abo -e "$2" "$1" | cut -d: -f1); do
    printf "$4" | dd of="$1" bs=1 seek=$((at + $3)) conv=notrunc 2> /dev/null
    found=1
  done
  [ $found = 1 ] || { echo "interface: no '$2' in $1"; exit 1; }
}

n=0; fail=0
# t <description> <exit code> <text of standard error> <program>
t() {
  local rc err
  n=$((n+1))
  timeout 60 "$T/build/loader/macho-run" --native "$4" > /dev/null 2> "$OUT/err"; rc=$?
  err=$(cat "$OUT/err")
  if [ $rc != "$2" ] || [[ $err != *"$3"* ]]; then
    echo "FAIL $1: status $rc, expected $2; $err"
    fail=$((fail+1))
  fi
}

TAG="macho-run interface" # the number follows 20 bytes after it
for a in $ARCHS; do
  [ -x "$OUT/$a-static" ] || continue
  # Not every aarch64 CPU has AArch32.
  if [ $a = armv7 ] && "$B/build/loader/macho-run" --native "$OUT/$a-static" 2>&1 | grep -q 'no AArch32'; then continue; fi
  tree
  t "$a static" 42 "" "$OUT/$a-static"
  t "$a dynamic" 42 "" "$OUT/$a-dynamic"
  helper=$a; [ $a != armv7 ] || helper=arm
  for p in static dynamic; do
    tree; alter "$T/build/native-runner/$helper" "$TAG" 20 '\143'
    t "$a $p, newer helper" 118 "native-runner/$helper: the native helper has interface 99" "$OUT/$a-$p"
    t "$a $p, newer helper, what to build" 118 "build macho-run again (make loader)" "$OUT/$a-$p"
    tree; alter "$T/build/native-runner/$helper" "$TAG" 20 '\000'
    t "$a $p, older helper" 118 "build the native helper again (make native)" "$OUT/$a-$p"
    tree; alter "$T/build/native-runner/$helper" "$TAG" 0 'X'
    t "$a $p, helper without number" 118 "the native helper has no interface number" "$OUT/$a-$p"
  done
  tree; for f in "$T"/build/macho-runtime/*/libsystem; do alter "$f" "$TAG" 20 '\000'; done
  t "$a, older runtime" 118 "build the runtime again (make rt-all)" "$OUT/$a-dynamic"
  t "$a static, older runtime" 42 "" "$OUT/$a-static"
  tree; for f in "$T"/build/macho-runtime/*/libsystem; do alter "$f" _mrun_interface 0 X; done
  t "$a, runtime without number" 118 "libsystem: the runtime has no interface number" "$OUT/$a-dynamic"
done
rm -rf "${T:?}"
echo "interface: $n checks, $fail failed"
[ $n != 0 ] && [ $fail = 0 ]
