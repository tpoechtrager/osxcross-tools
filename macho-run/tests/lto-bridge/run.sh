#!/usr/bin/env bash
# The libLTO bridge (src/lto-bridge) without Apple's tools. client.c links bitcode through the C interface of libLTO,
# with the libLTO.so of the host and with the bridge; both must write the same objects. The bridge runs as a Linux
# library and as the Mach-O libLTO.dylib in macho-run. Also: what happens when the library is missing, the bitcode is
# damaged, the linker forks, or one of the two processes is killed. fake.c stands in for libLTO.so where that of LLVM
# cannot be made to do something.
# Run: tests/lto-bridge/run.sh. LTO_CLANG is the Clang that writes the bitcode (default: clang in CLANG_DIR or PATH).
# MACHO_RUN_LIBLTO is the libLTO.so (default: that of LTO_CLANG), of LLVM 5 or later and not older than LTO_CLANG.
# LTO_TEST_ARCHS="x86_64 arm64" selects the Mach-O clients (default: that of the host).
# LTO_BRIDGE_OUT is the output directory.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-$(uname -m | sed 's/aarch64/arm64/')} MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh"
OUT=${LTO_BRIDGE_OUT:-$TMPDIR/lto-bridge}
[ "$(uname -s)" = Linux ] || { echo "lto-bridge: skipped, only for Linux hosts"; exit 0; }
LTO_CLANG=${LTO_CLANG:-$CLANG_DIR/clang}
export MACHO_RUN_LIBLTO=${MACHO_RUN_LIBLTO:-$(dirname "$(readlink -f "$LTO_CLANG")")/../lib/libLTO.so}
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
# status <expected> <actual>
status() { [ "$2" = "$1" ] || { echo "  exit status $2, not $1"; return 1; }; }
# wrap <dir>: the helper in dir runs through a script that notes its process ID. With LTO_TEST_GONE, the script ends
# with status 7 after the greeting of a helper. LTO_TEST_VMEM limits the address space of the helper, in KiB.
wrap() {
  mv "$1/lto-helper" "$1/real-helper"
  cat > "$1/lto-helper" << 'X'
#!/bin/sh
echo $$ > "$LTO_TEST_PID"
if [ -n "$LTO_TEST_GONE" ]; then
  printf '\001\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000' >&3
  exit 7
fi
[ -z "$LTO_TEST_VMEM" ] || ulimit -v "$LTO_TEST_VMEM"
exec "$(dirname "$0")/real-helper" "$@"
X
  chmod +x "$1/lto-helper"
}
# gone <pid>: whether the process ends within 10 seconds.
gone() {
  local i
  for ((i = 0; i < 100; i++)); do kill -0 "$1" 2> /dev/null || return 0; sleep 0.1; done
  return 1
}

"$CLANG_DIR/clang++" -std=c++14 -O2 -Wall "$B/src/lto-bridge/helper.cpp" -o linux/lto-helper -ldl -lpthread &&
  "$CLANG_DIR/clang" -std=gnu11 -D_GNU_SOURCE -O2 -Wall -fPIC -shared -fvisibility=hidden "$B/src/lto-bridge/bridge.c" \
    -o linux/libLTO.dylib -lpthread &&
  "$CLANG_DIR/clang" -D_GNU_SOURCE -O2 -Wall "$S/client.c" -o client-linux -lpthread -ldl || die "cannot build for Linux"
wrap linux
# The functions that fake.c does not have.
sed -n 's/^ *F([^,]*, \([a-z_0-9]*\), .*/__attribute__((weak)) void* \1(void) { return 0; }/p' \
  "$B/src/lto-bridge/helper.cpp" > stubs.c
"$CLANG_DIR/clang" -D_GNU_SOURCE -O2 -fPIC -shared "$S/fake.c" stubs.c -o fake.so || die "cannot build fake.so"
export LTO_TEST_PID=$OUT/helper.pid

cat > a.c << 'X'
int printf(const char*, ...);
int twice(int);
int keep_a(int x) { return twice(x) + 1; }
int main(void) { return printf("%d\n", keep_a(20)) != 3; }
X
# Clang 15 to 19 crash on module-level inline assembly with ThinLTO for arm64.
cat > b.c << 'X'
#if __clang_major__ >= 20
__asm__(".globl _from_asm\n_from_asm = _outside\n");
#endif
static int seven(int x) { return x * 7; }
__attribute__((weak)) int data = 3;
int twice(int x) { return 2 * x; }
int keep_b(int x) { return seven(x) + twice(x) + data; }
X
# The architectures of the bitcode: those for which this LLVM has a target. The other tests use the first one.
archs="arm64 x86_64"
"$LTO_CLANG" -target arm64-apple-macosx10.15 -c -x c /dev/null -o target.o 2> /dev/null || archs=x86_64
b=${archs%% *}
for a in $archs; do for m in full thin; do for s in a b; do
  "$LTO_CLANG" -target $a-apple-macosx10.15 -O2 -flto=$m -c $s.c -o $s-$a-$m.o || die "cannot compile $s.c for $a"
done; done; done
head -c 1200 a-$b-full.o > damaged.o
# A target without a Mach-O CPU type.
"$LTO_CLANG" -target x86_64-linux-gnu -O2 -flto -c a.c -o elf.o || die "cannot compile a.c for Linux"

# direct <mode> <output prefix> <bitcode>...: the client with the libLTO.so itself
direct() { CLIENT_DIRECT=1 "$OUT/client-linux" "$MACHO_RUN_LIBLTO" "$@"; }
same() { # <direct prefix> <prefix> <count>
  local i
  for ((i = 0; i < $3; i++)); do cmp "$1.$i" "$2.$i" || return 1; done
}

# compare <name> <command with the bridge>...
compare() {
  local name=$1 a m k n; shift
  for a in $archs; do for m in full thin threads old; do
    k=full; [ $m = thin ] && k=thin
    n=1; case $m in thin | threads) n=2 ;; esac
    CLIENT_SYMBOLS=1 direct $m direct-$a-$m a-$a-$k.o b-$a-$k.o > direct.txt || die "libLTO.so cannot link the test files"
    CLIENT_SYMBOLS=1 "$@" $m "$name-$a-$m" a-$a-$k.o b-$a-$k.o > "$name.txt"
    ok "$name: $a, $m: exit status" status 0 $?
    ok "$name: $a, $m: the same objects" same direct-$a-$m "$name-$a-$m" $n
    # The output of the threads is mixed.
    ok "$name: $a, $m: the same symbols" cmp <(sort direct.txt) <(sort "$name.txt")
  done; done

  # A relative path means the same file on both sides, also after chdir.
  mkdir -p "$name-dir"
  CLIENT_CHDIR=$name-dir CLIENT_MERGED=merged.bc "$@" full "$OUT/$name-merged" "$OUT/a-$b-full.o" "$OUT/b-$b-full.o"
  ok "$name: merged module: exit status" status 0 $?
  ok "$name: the merged module is in the working directory" test -s "$name-dir/merged.bc"
  mkdir -p "$name-dir/objects" "$name-dir/cache"
  CLIENT_CHDIR=$name-dir CLIENT_OBJECTS=objects CLIENT_CACHE=cache "$@" thin "$OUT/$name-files" "$OUT/a-$b-thin.o" \
    "$OUT/b-$b-thin.o" > "$name.txt"
  ok "$name: object files: exit status" status 0 $?
  ok "$name: ThinLTO writes object files" has "0 objects, 2 object files" "$name.txt"
  ok "$name: the first object file is there" test -s "$(sed -n 2p "$name.txt")"
  ok "$name: ThinLTO has a cache" test -n "$(ls "$name-dir/cache" 2> /dev/null)"

  # Errors.
  "$@" full bad damaged.o > "$name.txt" 2>&1
  ok "$name: damaged bitcode: exit status" status 1 $?
  if (direct full bad damaged.o) > direct.txt 2>&1; [ $? -lt 128 ]; then
    ok "$name: damaged bitcode: a message" test -s direct.txt
    ok "$name: damaged bitcode: the same message" cmp direct.txt "$name.txt"
  else # LLVM 11 to 15 crash. The bridge reports how the helper ended.
    ok "$name: damaged bitcode: a message" has "lto-helper was ended by signal" "$name.txt"
  fi
  "$@" old bad elf.o > "$name.txt" 2>&1
  ok "$name: no CPU type: exit status" status 1 $?
  direct old bad elf.o > direct.txt 2>&1
  ok "$name: no CPU type: the same message" cmp direct.txt "$name.txt"
  for m in full thin; do
    CLIENT_PIC=99 "$@" $m bad a-$b-$m.o > "$name.txt" 2>&1
    ok "$name: $m: unknown PIC model: exit status" status 1 $?
    ok "$name: $m: unknown PIC model: the message" has "set_pic_model: Unknown PIC model" "$name.txt"
    MACHO_RUN_LIBLTO= "$@" $m bad a-$b-$m.o > "$name.txt" 2>&1
    ok "$name: $m: no library: exit status" status 1 $?
    ok "$name: $m: no library: the message" has "MACHO_RUN_LIBLTO is not set" "$name.txt"
    CLIENT_OPTION=-no-such-option timeout 60 "$@" $m bad a-$b-$m.o > "$name.txt" 2>&1
    ok "$name: $m: LLVM ends the helper: exit status" status 1 $?
    ok "$name: $m: LLVM ends the helper: the message" has "lto-helper ended with status 1" "$name.txt"
  done
  MACHO_RUN_LIBLTO=/no/such.so "$@" full bad a-$b-full.o > "$name.txt" 2>&1
  ok "$name: a library that does not exist" has "/no/such.so" "$name.txt"
  LTO_TEST_GONE=1 timeout 60 "$@" full bad a-$b-full.o > "$name.txt" 2>&1
  ok "$name: the helper is gone before the first call: exit status" status 1 $?
  ok "$name: the helper is gone before the first call: the message" has "lto-helper ended with status 7" "$name.txt"
  LTO_TEST_VMEM=50000 MACHO_RUN_LIBLTO=$OUT/fake.so timeout 60 "$@" full bad a-$b-full.o > "$name.txt" 2>&1
  ok "$name: no thread for a connection" has "lto-helper gave no connection: Resource temporarily" "$name.txt"

  direct full direct-fork a-$b-full.o || die "libLTO.so cannot link a-$b-full.o"
  timeout 60 "$@" fork "$name-fork" a-$b-full.o > "$name.txt" 2>&1
  ok "$name: fork: exit status" status 0 $?
  ok "$name: fork: the child gets an error" has "child: optimize 1: lto-helper belongs to the parent process" "$name.txt"
  ok "$name: fork: the child creates no module" has "child: module 0" "$name.txt"
  ok "$name: fork: the parent goes on" same direct-fork "$name-fork" 1

  MACHO_RUN_LIBLTO=$OUT/fake.so timeout 60 "$@" diagnostics bad a-$b-full.o > "$name.txt" 2>&1
  ok "$name: diagnostics: exit status" status 0 $?
  ok "$name: diagnostics: severity and text" has "diagnostic 1: fake warning" "$name.txt"
  ok "$name: diagnostics: one call with the context" has "diagnostics: 1" "$name.txt"
  ok "$name: diagnostics: a cleared handler" has "fake: the handler of LLVM" "$name.txt"
  MACHO_RUN_LIBLTO=$OUT/fake.so timeout 60 "$@" fails bad a-$b-full.o > "$name.txt" 2>&1
  ok "$name: two failures at the same time: each its message" has "own messages: 2" "$name.txt"
}

# released <name> <command with the bridge>...: after the code generators are disposed of, the helper has no memory file
# mapped
released() {
  local name=$1 m k client maps in i; shift
  for m in thin old; do
    k=full; [ $m = thin ] && k=thin
    rm -f fifo "$LTO_TEST_PID" paused
    mkfifo fifo
    CLIENT_PAUSE=$OUT/paused timeout 60 "$@" $m "$name-released" a-$b-$k.o b-$b-$k.o < fifo > "$name.txt" 2>&1 &
    client=$!
    exec {in}> fifo
    for ((i = 0; i < 600; i++)); do [ -e paused ] && break; sleep 0.1; done
    maps=$(grep -c memfd:lto "/proc/$(cat "$LTO_TEST_PID")/maps")
    (echo >&$in) 2> /dev/null # a client that failed is gone
    wait $client
    ok "$name: $m: released: exit status" status 0 $?
    ok "$name: $m: all memory files are released" test "$maps" = 0
    exec {in}>&-
  done
}

# killed <name> <command with the bridge>...: kills one side while a call runs, which fake.so never ends
killed() {
  local name=$1 m helper client victim i; shift
  for m in full thin; do
    for victim in helper client; do
      rm -f "$LTO_TEST_PID" client.pid blocked
      MACHO_RUN_LIBLTO=$OUT/fake.so LTO_TEST_BLOCKED=$OUT/blocked CLIENT_PIDFILE=$OUT/client.pid \
        timeout 60 "$@" $m bad a-$b-$m.o > "$name.txt" 2>&1 &
      client=$!
      for ((i = 0; i < 600; i++)); do [ -e blocked ] && break; sleep 0.1; done
      ok "$name: $m: a call runs" test -e blocked
      helper=$(cat "$LTO_TEST_PID")
      if [ $victim = helper ]; then
        kill -9 "$helper"
        wait $client
        ok "$name: $m: the helper is killed: exit status" status 1 $?
        ok "$name: $m: the helper is killed: the message" has "lto-helper was ended by signal 9" "$name.txt"
      else
        kill -9 "$(cat client.pid)"
        ok "$name: $m: the linker is killed, the helper ends" gone "$helper"
        wait $client 2> /dev/null
      fi
    done
  done
}

compare linux "$OUT/client-linux" "$OUT/linux/libLTO.dylib"
released linux "$OUT/client-linux" "$OUT/linux/libLTO.dylib"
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
  wrap "$a" # the helper that build.sh has built
  compare "$a" "$LOADER" $mode "$OUT/client-$a" "$OUT/$a/libLTO.dylib"
  released "$a" "$LOADER" $mode "$OUT/client-$a" "$OUT/$a/libLTO.dylib"
  killed "$a" "$LOADER" $mode "$OUT/client-$a" "$OUT/$a/libLTO.dylib"
done
echo "lto-bridge: $checks checks, $fail failed"
[ $fail = 0 ]
