#!/usr/bin/env bash
# The libLTO bridge (src/lto-bridge) without Apple's tools. client.c links bitcode through the C interface of libLTO,
# with the libLTO.so of the host and with the bridge; both must write the same objects. The bridge runs as a Linux
# library and as the Mach-O libLTO.dylib in macho-run. Also: what happens when the library is missing, the bitcode is
# damaged, or one of the two processes is killed.
# Run: tests/lto-bridge/run.sh. MACHO_RUN_LIBLTO is the libLTO.so (default: that of the Clang in PATH); its LLVM must not
# be older than this Clang. LTO_TEST_ARCHS="x86_64 arm64" selects the Mach-O clients (default: that of the host).
# LTO_BRIDGE_OUT is the output directory.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-$(uname -m | sed 's/aarch64/arm64/')} MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh"
OUT=${LTO_BRIDGE_OUT:-$TMPDIR/lto-bridge}
[ "$(uname -s)" = Linux ] || { echo "lto-bridge: skipped, only for Linux hosts"; exit 0; }
export MACHO_RUN_LIBLTO=${MACHO_RUN_LIBLTO:-$(dirname "$(readlink -f "$CLANG_DIR/clang")")/../lib/libLTO.so}
[ -f "$MACHO_RUN_LIBLTO" ] || { echo "lto-bridge: skipped, no $MACHO_RUN_LIBLTO"; exit 0; }
MACHO_RUN_LIBLTO=$(readlink -f "$MACHO_RUN_LIBLTO")
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # not that of the user
export MACHO_RUN_QUIET=1 # no note about dynarmic in the outputs
LOADER=${MACHO_RUN_LOADER:-$B/build/loader/macho-run}
S=$B/tests/lto-bridge
rm -rf "${OUT:?}"
mkdir -p "$OUT/linux"
cd "$OUT" || exit 1

fail=0 checks=0
ok() { # <name> <command>...
  local name=$1; shift
  checks=$((checks + 1))
  if "$@"; then echo "ok   $name"; else echo "FAIL $name"; fail=$((fail + 1)); fi
}
has() { grep -qF -- "$1" "$2" || { echo "  no \"$1\" in $2:"; sed 's/^/  /' "$2"; return 1; }; }
die() { echo "lto-bridge: $*" >&2; exit 1; }
# gone <pid>: whether the process ends within 10 seconds.
gone() {
  local i
  for ((i = 0; i < 100; i++)); do kill -0 "$1" 2> /dev/null || return 0; sleep 0.1; done
  return 1
}

"$CLANG_DIR/clang++" -std=c++14 -O2 -Wall "$B/src/lto-bridge/helper.cpp" -o linux/real-helper -ldl -lpthread &&
  "$CLANG_DIR/clang" -std=gnu11 -D_GNU_SOURCE -O2 -Wall -fPIC -shared -fvisibility=hidden "$B/src/lto-bridge/bridge.c" \
    -o linux/libLTO.dylib -lpthread &&
  "$CLANG_DIR/clang" -D_GNU_SOURCE -O2 -Wall "$S/client.c" -o client-linux -lpthread -ldl || die "cannot build for Linux"
# The helper of the tests notes its process ID.
printf '#!/bin/sh\necho $$ > "$LTO_TEST_PID"\nexec "%s" "$@"\n' "$OUT/linux/real-helper" > linux/lto-helper
chmod +x linux/lto-helper
export LTO_TEST_PID=$OUT/helper.pid

cat > a.c << 'X'
int printf(const char*, ...);
int twice(int);
int keep_a(int x) { return twice(x) + 1; }
int main(void) { return printf("%d\n", keep_a(20)) != 3; }
X
cat > b.c << 'X'
__asm__(".globl _from_asm\n_from_asm = _outside\n");
static int seven(int x) { return x * 7; }
__attribute__((weak)) int data = 3;
int twice(int x) { return 2 * x; }
int keep_b(int x) { return seven(x) + twice(x) + data; }
X
for a in arm64 x86_64; do for m in full thin; do for s in a b; do
  "$CLANG_DIR/clang" -target $a-apple-macos14 -O2 -flto=$m -c $s.c -o $s-$a-$m.o || die "cannot compile $s.c for $a"
done; done; done
head -c 1200 a-arm64-full.o > damaged.o

# direct <mode> <output prefix> <bitcode>...: the client with the libLTO.so itself
direct() { "$OUT/client-linux" "$MACHO_RUN_LIBLTO" "$@"; }
same() { # <direct prefix> <prefix> <count>
  local i
  for ((i = 0; i < $3; i++)); do cmp "$1.$i" "$2.$i" || return 1; done
}

# compare <name> <command with the bridge>...
compare() {
  local name=$1 a m k n; shift
  for a in arm64 x86_64; do for m in full thin threads old; do
    k=full; [ $m = thin ] && k=thin
    n=1; case $m in thin | threads) n=2 ;; esac
    CLIENT_SYMBOLS=1 direct $m direct-$a-$m a-$a-$k.o b-$a-$k.o > direct.txt || die "libLTO.so cannot link the test files"
    CLIENT_SYMBOLS=1 "$@" $m "$name-$a-$m" a-$a-$k.o b-$a-$k.o > "$name.txt"
    ok "$name: $a, $m: the same objects" same direct-$a-$m "$name-$a-$m" $n
    # The output of the threads is mixed.
    ok "$name: $a, $m: the same symbols" cmp <(sort direct.txt) <(sort "$name.txt")
  done; done

  # A relative path means the same file on both sides, also after chdir.
  mkdir -p "$name-dir"
  CLIENT_CHDIR=$name-dir CLIENT_MERGED=merged.bc "$@" full "$OUT/$name-merged" "$OUT/a-arm64-full.o" "$OUT/b-arm64-full.o"
  ok "$name: the merged module is in the working directory" test -s "$name-dir/merged.bc"
  mkdir -p "$name-dir/objects" "$name-dir/cache"
  CLIENT_CHDIR=$name-dir CLIENT_OBJECTS=objects CLIENT_CACHE=cache "$@" thin "$OUT/$name-files" "$OUT/a-arm64-thin.o" \
    "$OUT/b-arm64-thin.o" > "$name.txt"
  ok "$name: ThinLTO writes object files" has "0 objects, 2 object files" "$name.txt"
  ok "$name: the first object file is there" test -s "$(sed -n 2p "$name.txt")"
  ok "$name: ThinLTO has a cache" test -n "$(ls "$name-dir/cache" 2> /dev/null)"

  # Errors.
  "$@" full bad damaged.o > "$name.txt" 2>&1
  direct full bad damaged.o > direct.txt 2>&1
  ok "$name: damaged bitcode: the same message" cmp direct.txt "$name.txt"
  MACHO_RUN_LIBLTO= "$@" full bad a-arm64-full.o > "$name.txt" 2>&1
  ok "$name: no library" has "MACHO_RUN_LIBLTO is not set" "$name.txt"
  MACHO_RUN_LIBLTO=/no/such.so "$@" full bad a-arm64-full.o > "$name.txt" 2>&1
  ok "$name: a library that does not exist" has "/no/such.so" "$name.txt"
  for m in full thin; do
    CLIENT_OPTION=-no-such-option timeout 60 "$@" $m bad a-arm64-$m.o > "$name.txt" 2>&1
    ok "$name: $m: LLVM ends the helper" has "lto-helper ended with status 1" "$name.txt"
  done
}

# killed <name> <command with the bridge>...: needs a helper that writes LTO_TEST_PID
killed() {
  local name=$1 m helper client victim in i; shift
  for m in full thin; do
    for victim in helper client; do
      rm -f fifo "$LTO_TEST_PID" ready
      mkfifo fifo
      CLIENT_PAUSE=ready timeout 60 "$@" $m bad a-arm64-$m.o < fifo > "$name.txt" 2>&1 &
      client=$!
      exec {in}> fifo
      for ((i = 0; i < 200; i++)); do [ -e ready ] && break; sleep 0.1; done
      helper=$(cat "$LTO_TEST_PID")
      if [ $victim = helper ]; then
        kill -9 "$helper"
        echo >&$in
        wait $client
        ok "$name: $m: the helper is killed" has "lto-helper was ended by signal 9" "$name.txt"
      else
        kill -9 "$(cat ready)"
        ok "$name: $m: the linker is killed, the helper ends" gone "$helper"
        wait $client 2> /dev/null
      fi
      exec {in}>&-
    done
  done
}

compare linux "$OUT/client-linux" "$OUT/linux/libLTO.dylib"
killed linux "$OUT/client-linux" "$OUT/linux/libLTO.dylib"

case $(uname -m) in x86_64) host=x86_64 ;; aarch64) host=arm64 ;; *) host= ;; esac
for a in ${LTO_TEST_ARCHS-$host}; do
  # Another architecture runs in dynarmic if the loader has it, else in Unicorn.
  mode=--native; [ "$a" = "$host" ] || mode=
  if ! why=$("$B/tests/have-runtime.sh" "$a:macos"); then echo "lto-bridge: $a skipped, $why"; continue; fi
  mkdir -p "$a"
  LTO_ARCHS=$a LTO_OUT=$OUT/$a "$B/src/lto-bridge/build.sh" > "$a/build.log" 2>&1 &&
    env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a "$S/../clang-ref" -O2 -Wall -fuse-ld="$LD" \
      "$S/client.c" -o "client-$a" >> "$a/build.log" 2>&1 || { cat "$a/build.log"; die "cannot build for $a"; }
  cp linux/lto-helper "$a/lto-helper"
  compare "$a" "$LOADER" $mode "$OUT/client-$a" "$OUT/$a/libLTO.dylib"
  killed "$a" "$LOADER" $mode "$OUT/client-$a" "$OUT/$a/libLTO.dylib"
done
echo "lto-bridge: $checks checks, $fail failed"
[ $fail = 0 ]
