#!/usr/bin/env bash
# The choice between the native mode, Unicorn and dynarmic (a loader built with DYNARMIC=1), the messages of
# macho-run about it, its children and the environment of the programs (tests/selftest/mode.c). Run: tests/mode.sh [-v]. Needs the runtimes of x86_64, i386, arm64,
# arm64-macos, arm64_32 and armv7. MODE_PREBUILT=1 runs the programs that an earlier run built into MODE_OUT, copied to
# a host without SDK and ld64, such as a phone. MODE_RUN is another loader to test (a relative path is relative to the
# macho-run directory); it needs Unicorn. A 32-bit one is checked as the host of i386 or armv7 programs.
# Each build below names its architecture. Without one here, env.sh would export the target triple of the host.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-armv7}
. "$(dirname "$0")/../env.sh"
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # of dynarmic, not that of the user
R=${MODE_RUN:-macho-run}; case $R in /*) ;; *) R=$B/$R;; esac
OUT=${MODE_OUT:-$TMPDIR/mode}; mkdir -p "$OUT"
VERBOSE=0; [ "$1" = -v ] && VERBOSE=1
# The tests set these.
unset MACHO_RUN_QUIET MACHO_RUN_UNICORN MACHO_RUN_TEST_CPU_WITHOUT
HOST=$(uname -m)
[ "$(uname -s)" = Linux ] && { [ "$HOST" = x86_64 ] || [ "$HOST" = aarch64 ]; } || { echo "mode: skipped, no native mode on this host"; exit 0; }
# Byte 5 of the ELF header of a 32-bit loader is 1.
[ "$(od -An -tu1 -j4 -N1 "$R" | tr -d ' ')" != 1 ] || { [ "$HOST" = x86_64 ] && HOST=i386 || HOST=arm; }
CPUS=$(env -u OMP_NUM_THREADS -u OMP_THREAD_LIMIT nproc)
# With a 32-bit loader a native 32-bit ARM program sees only the CPUs that have AArch32, on some SoCs not all.
if [ $HOST = arm ] && [ -r /sys/devices/system/cpu/aarch32_el0 ]; then
  CPUS=$(tr , '\n' < /sys/devices/system/cpu/aarch32_el0 | awk -F- '{ n += $NF - $1 + 1 } END { print n }')
fi
[ "$CPUS" != 1 ] || { echo "mode: skipped, one CPU: the programs cannot tell the modes apart"; exit 0; }
# A loader with dynarmic runs arm64 programs in it that would otherwise run in Unicorn, on x86_64 hosts.
DY=0
case $("$R" --dynarmic 2>&1) in *"without dynarmic"*) ;; *) DY=1;; esac
[ $DY = 1 ] || echo "mode: the loader has no dynarmic, its choice is not tested"

build() { # name arch platform source [link options]
  local name=$1 arch=$2 platform=$3 src=$4; shift 4
  env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$arch MACHO_RUN_PLATFORM=$platform "$B/tests/clang-ref" -w -O2 -c "$src" -o "$OUT/$name.o" &&
    env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$arch MACHO_RUN_PLATFORM=$platform MACHO_RUN_LDFLAGS="$*" "$B/tests/link-static" \
      -o "$OUT/$name" "$OUT/$name.o" || { echo "mode: cannot build $name"; exit 1; }
}
if [ "${MODE_PREBUILT:-0}" != 1 ]; then
  why=$("$B/tests/have-runtime.sh" x86_64:ios-sim i386 arm64 arm64:macos arm64_32 armv7) || { echo "mode: skipped, $why"; exit 0; }
  S=$B/tests/selftest
  build x86_64 x86_64 ios-sim "$S/mode.c"
  build i386 i386 macos "$S/mode.c" -pagezero_size 0x10000
  build lowtext i386 macos "$S/mode.c"
  build hightext i386 macos "$S/mode.c" -pagezero_size 0x10000 -image_base 0xb0000000
  build arm64 arm64 ios "$S/mode.c"
  build arm64-macos arm64 macos "$S/mode.c"
  build arm64_32 arm64_32 ios "$S/mode.c"
  build armv7 armv7 ios "$S/mode.c" -pagezero_size 0x10000
  for a in x86_64 arm64 armv7; do
    platform=ios; [ $a = x86_64 ] && platform=ios-sim
    build fat-$a $a $platform "$S/fatarch.c" $([ $a = armv7 ] && echo -pagezero_size 0x10000)
  done
  "$LIPO" -create "$OUT/fat-x86_64" "$OUT/fat-arm64" -output "$OUT/fat64" &&
    "$LIPO" -create "$OUT/fat-armv7" "$OUT/fat-arm64" -output "$OUT/fat-arm" || exit 1
  # For the warning about pointer authentication (tests/color.py) and the choice, if its runtime is built.
  [ ! -d "$B/build/macho-runtime/arm64e-macos" ] || build arm64e arm64e macos "$S/mode.c"
  # Programs with a sanitizer whose memory dynarmic does not have, as far as macho-run can tell: a runtime that is
  # linked statically has its symbols. asan-dylib loads a dylib that loads one with the name of a runtime.
  for s in asan lsan tsan; do
    printf 'void __%s_init(void) {}\n#include "%s"\n' $s "$S/mode.c" > "$OUT/$s.c"
    build $s arm64 macos "$OUT/$s.c"
  done
  arm64dyn() { MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos "$B/tests/clang-ref" -w -O2 -fuse-ld="$LD" "$@" || exit 1; }
  echo "int runtime(void) { return 0; }" > "$OUT/runtime.c"
  echo "int runtime(void); int mid(void) { return runtime(); }" > "$OUT/mid.c"
  arm64dyn -dynamiclib -install_name @loader_path/libclang_rt.asan_test.dylib "$OUT/runtime.c" \
    -o "$OUT/libclang_rt.asan_test.dylib"
  arm64dyn -dynamiclib -install_name @rpath/libmid.dylib "$OUT/mid.c" "$OUT/libclang_rt.asan_test.dylib" \
    -o "$OUT/libmid.dylib"
  arm64dyn "$S/mode.c" "$OUT/libmid.dylib" -Wl,-rpath,@executable_path -o "$OUT/asan-dylib"
  arm64dyn "$S/mode.c" -o "$OUT/dynamic"
  # x86_64h is x86_64 with another CPU subtype (at offset 8 of the header).
  cp "$OUT/x86_64" "$OUT/x86_64h" && printf '\010' | dd of="$OUT/x86_64h" bs=1 seek=8 conv=notrunc 2> /dev/null
  "$LIPO" -create "$OUT/x86_64" "$OUT/x86_64h" -output "$OUT/fat-h" || exit 1
  # Slices that differ: the exit code is 65 from the x86_64h slice and 64 from the x86_64 slice. fat-slice is a
  # program with both; main-dylib is an x86_64 program whose dylib libslice.dylib has both.
  dynamic() { MACHO_RUN_ARCH=x86_64 MACHO_RUN_PLATFORM=ios-sim "$B/tests/clang-ref" -w -O2 -fuse-ld="$LD" "$@" || exit 1; }
  haswell() { printf '\010' | dd of="$1" bs=1 seek=8 conv=notrunc 2> /dev/null; }
  for s in 64 65; do
    echo "int main(void) { return $s; }" > "$OUT/slice$s.c"
    build slice$s x86_64 ios-sim "$OUT/slice$s.c"
    echo "int slice(void) { return $s; }" > "$OUT/lib$s.c"
    dynamic -dynamiclib -install_name @loader_path/libslice.dylib "$OUT/lib$s.c" -o "$OUT/lib$s.dylib"
  done
  echo "int slice(void); int main(void) { return slice(); }" > "$OUT/main-dylib.c"
  haswell "$OUT/slice65" && haswell "$OUT/lib65.dylib" &&
    "$LIPO" -create "$OUT/slice64" "$OUT/slice65" -output "$OUT/fat-slice" &&
    "$LIPO" -create "$OUT/lib64.dylib" "$OUT/lib65.dylib" -output "$OUT/libslice.dylib" || exit 1
  dynamic "$OUT/main-dylib.c" "$OUT/lib64.dylib" -o "$OUT/main-dylib"
  echo "int main(void) { return 86; }" > "$OUT/slice86.c"
  build slice86 i386 macos "$OUT/slice86.c" -pagezero_size 0x10000
  "$LIPO" -create "$OUT/slice86" "$OUT/slice65" -output "$OUT/fat-i386-h" || exit 1
fi

n=0; fail=0
# t <description> <exit code> <standard output> <standard error> <command>...: the output and the error are compared as
# a whole; "~text" means: contains this text, "*" means: anything.
t() {
  local name=$1 want=$2 out=$3 err=$4 rc o e ok=1; shift 4
  n=$((n+1))
  timeout 60 "$@" > "$OUT/out" 2> "$OUT/err"; rc=$?
  o=$(cat "$OUT/out"); e=$(cat "$OUT/err")
  [ $rc = "$want" ] || ok=0
  match() { case $2 in '*') true;; '~'*) [[ $1 == *"${2#\~}"* ]];; *) [ "$1" = "$2" ];; esac; }
  match "$o" "$out" || ok=0
  match "$e" "$err" || ok=0
  if [ $ok = 1 ]; then [ $VERBOSE = 0 ] || echo "ok   $name"
  else fail=$((fail+1)); echo "FAIL $name: exit $rc, expected $want"; echo "  stdout: $o"; echo "  stderr: $e"; fi
}
# The short commit of dynarmic, which the message names.
COMMIT=$("$R" "$OUT/arm64" 2>&1 | sed -n 's/.*running in dynarmic \([0-9a-f]\{8\}\) (experimental).*/\1/p')
unicorn() { echo "macho-run: $1: running in Unicorn (much slower)."; }
dynarmic() { echo "macho-run: $1: running in dynarmic $COMMIT (experimental). If it crashes or gives wrong results, try ${2:---unicorn}."; }
NATIVE=cpus=$CPUS UNI=cpus=1
# The message about an arm64 program on a host that cannot run it.
emu64() { if [ $DY = 1 ]; then dynarmic "$@"; else unicorn "$1"; fi; }
# What an arm64 program on such a host prints: dynarmic has real threads, Unicorn one CPU for all of them.
FOR=$UNI; [ $DY = 0 ] || FOR=$NATIVE

case $HOST in
x86_64) P=$OUT/x86_64 FOREIGN=$OUT/arm64 FLINE=$(emu64 "arm64 program on an x86_64 host");;
aarch64) P=$OUT/arm64 FOREIGN=$OUT/x86_64 FLINE=$(unicorn "x86_64 program on an aarch64 host");;
i386) P=$OUT/i386 FOREIGN=$OUT/arm64 FLINE=$(unicorn "arm64 program, but this macho-run is 32-bit");;
arm) P=$OUT/armv7 FOREIGN=$OUT/arm64 FLINE=$(unicorn "arm64 program, but this macho-run is 32-bit");;
esac

# The choice of the mode.
t "no option" 0 $NATIVE "" "$R" "$P"
t "--native" 0 $NATIVE "" "$R" --native "$P"
t "--unicorn" 0 $UNI "" "$R" --unicorn "$P"
t "other architecture" 0 $FOR "$FLINE" "$R" "$FOREIGN"
t "other architecture, --unicorn" 0 $UNI "" "$R" --unicorn "$FOREIGN"
t "other architecture, --native" 118 "" "~--native runs" "$R" --native "$FOREIGN"
t "--native --unicorn" 2 "" "~mutually exclusive" "$R" --native --unicorn "$P"
t "--native --gdb" 2 "" "~--gdb needs Unicorn" "$R" --native --gdb 0 "$P"
# --check-align is for 32-bit ARM, and the armv7 build of this program faults under it.
[ $HOST = arm ] || t "--check-align" 0 $UNI "$(unicorn "--check-align needs Unicorn")" "$R" --check-align "$P"
case $HOST in x86_64) CPU=haswell;; aarch64) CPU=max;; i386) CPU=penryn;; arm) CPU=a8;; esac
t "--cpu" 0 $UNI "$(unicorn "--cpu needs Unicorn")" "$R" --cpu $CPU "$P"
t "--max-insns" 0 $UNI "$(unicorn "--max-insns needs Unicorn")" "$R" --max-insns 100000000 "$P"
t "--slice" 0 $UNI "$(unicorn "--slice needs Unicorn")" "$R" --slice 1000 "$P"
t "--native ignores --slice" 0 $NATIVE "" "$R" --native --slice 1000 "$P"
# --gdb waits for a debugger: look at what it has printed by then.
: > "$OUT/gdb.err"; "$R" --gdb 0 "$P" > /dev/null 2> "$OUT/gdb.err" & pid=$!
for i in $(seq 100); do grep -q "waiting for a debugger" "$OUT/gdb.err" && break; sleep 0.1; done
kill $pid 2> /dev/null; wait $pid 2> /dev/null
n=$((n+1))
[ "$(head -n 1 "$OUT/gdb.err")" = "$(unicorn "--gdb needs Unicorn")" ] || { fail=$((fail+1)); echo "FAIL --gdb: $(cat "$OUT/gdb.err")"; }

# A fixed segment where the native mode keeps the helper of 32-bit programs.
if [ $HOST = x86_64 ] || [ $HOST = i386 ]; then
  t "above the helper" 0 $UNI "~above the 0xa0000000" "$R" "$OUT/hightext"
  t "above the helper, --native" 118 "" "~where the native mode keeps its helper" "$R" --native "$OUT/hightext"
fi

# Universal files and --arch.
if [ $HOST = x86_64 ]; then
  t "universal" 64 "" "" "$R" "$OUT/fat64"
  t "universal --arch x86_64" 64 "" "" "$R" --arch x86_64 "$OUT/fat64"
  t "universal --arch arm64" 8 "" "$(emu64 "arm64 program on an x86_64 host")" "$R" --arch arm64 "$OUT/fat64"
  t "universal without a host slice" 9 "" "$(unicorn "armv7 program on an x86_64 host")" "$R" "$OUT/fat-arm"
  t "i386" 0 $NATIVE "" "$R" "$OUT/i386"
  if [ "$(cat /proc/sys/vm/mmap_min_addr)" -gt 4096 ]; then
    t "below mmap_min_addr" 0 $UNI "~: running in Unicorn (much slower). Set vm.mmap_min_addr=4096" "$R" "$OUT/lowtext"
    t "below mmap_min_addr, --native" 118 "" "~below vm.mmap_min_addr" "$R" --native "$OUT/lowtext"
  fi
elif [ $HOST = i386 ]; then
  # fat64 has an x86_64 and an arm64 slice, neither of which runs on the CPU here.
  t "universal without a host slice" 9 "" "$(unicorn "armv7 program on $(uname -m | sed 's/^/an /') host")" "$R" "$OUT/fat-arm"
  t "universal --arch x86_64" 64 "" "$(unicorn "x86_64 program, but this macho-run is 32-bit")" "$R" --arch x86_64 "$OUT/fat64"
  t "x86_64 program" 0 $UNI "$(unicorn "x86_64 program, but this macho-run is 32-bit")" "$R" "$OUT/x86_64"
  if [ "$(cat /proc/sys/vm/mmap_min_addr)" -gt 4096 ]; then
    t "below mmap_min_addr" 0 $UNI "~: running in Unicorn (much slower). Set vm.mmap_min_addr=4096" "$R" "$OUT/lowtext"
    t "below mmap_min_addr, --native" 118 "" "~below vm.mmap_min_addr" "$R" --native "$OUT/lowtext"
  fi
  t "--native, 64-bit program" 118 "" "~--native runs x86_64 programs with a 64-bit macho-run only" "$R" --native "$OUT/x86_64"
elif [ $HOST = arm ]; then
  t "universal armv7 and arm64" 9 "" "" "$R" "$OUT/fat-arm"
  t "universal --arch arm64" 8 "" "$(unicorn "arm64 program, but this macho-run is 32-bit")" "$R" --arch arm64 "$OUT/fat-arm"
  t "arm64_32" 0 $UNI "$(unicorn "arm64_32 program, but this macho-run is 32-bit")" "$R" "$OUT/arm64_32"
  t "--native, 64-bit program" 118 "" "~--native runs arm64 programs with a 64-bit macho-run only" "$R" --native "$OUT/arm64"
else
  t "universal" 8 "" "" "$R" "$OUT/fat64"
  t "universal --arch x86_64" 64 "" "$(unicorn "x86_64 program on an aarch64 host")" "$R" --arch x86_64 "$OUT/fat64"
  t "universal armv7 and arm64" 8 "" "" "$R" "$OUT/fat-arm"
  t "arm64_32" 0 $NATIVE "" "$R" "$OUT/arm64_32"
  t "armv7" 0 $NATIVE "" "$R" "$OUT/armv7"
  t "universal --arch armv7" 9 "" "" "$R" --arch armv7 "$OUT/fat-arm"
  t "armv7 without AArch32" 0 $UNI "$(unicorn "armv7 program, but this CPU has no AArch32")" \
    env MACHO_RUN_TEST_CPU_WITHOUT=aarch32 "$R" "$OUT/armv7"
fi

# macho-binfmt, as the kernel starts it: PATH ARGV0 ARG...
BF=$OUT/macho-binfmt; ln -sfn "$R" "$BF"
t "binfmt" 0 $NATIVE "" "$BF" "$P" prog
t "binfmt, MACHO_RUN_UNICORN=1" 0 $UNI "" env MACHO_RUN_UNICORN=1 "$BF" "$P" prog
BLINE=$FLINE
[ $DY = 0 ] || BLINE=$(dynarmic "arm64 program on an x86_64 host" MACHO_RUN_UNICORN=1)
t "binfmt, other architecture" 0 $FOR "$BLINE" "$BF" "$FOREIGN" prog
t "binfmt, MACHO_RUN_QUIET=1" 0 $FOR "" env MACHO_RUN_QUIET=1 "$BF" "$FOREIGN" prog
t "binfmt, environment" 0 "~FOO=host" "" env FOO=host "$BF" "$P" prog env FOO
t "MACHO_RUN_UNICORN without binfmt" 0 $NATIVE "" env MACHO_RUN_UNICORN=1 "$R" "$P"
t "MACHO_RUN_QUIET=1" 0 $FOR "" env MACHO_RUN_QUIET=1 "$R" "$FOREIGN"

# x86_64h.
if [ $HOST = x86_64 ]; then
  HMSG="macho-run: x86_64h program: your CPU lacks AVX2, FMA and BMI2 (Haswell or later required). Unicorn does not support AVX."
  if grep -qw avx2 /proc/cpuinfo; then
    t "x86_64h" 0 $NATIVE "" "$R" "$OUT/x86_64h"
    t "x86_64h, --unicorn" 118 "" "~Unicorn has no AVX" "$R" --unicorn "$OUT/x86_64h"
    t "x86_64 and x86_64h" 65 "" "" "$R" "$OUT/fat-slice"
    t "x86_64 and x86_64h, --arch x86_64" 64 "" "" "$R" --arch x86_64 "$OUT/fat-slice"
    t "x86_64 and x86_64h, --arch x86_64h" 65 "" "" "$R" --arch x86_64h "$OUT/fat-slice"
    t "x86_64 and x86_64h dylib" 65 "" "" "$R" "$OUT/main-dylib"
    t "i386 and x86_64h" 65 "" "" "$R" "$OUT/fat-i386-h"
    t "i386 and x86_64h, --arch x86_64h" 65 "" "" "$R" --arch x86_64h "$OUT/fat-i386-h"
  fi
  t "x86_64 and x86_64h, --unicorn" 64 "" "" "$R" --unicorn "$OUT/fat-slice"
  t "x86_64 and x86_64h, missing features, slice" 64 "" "" env MACHO_RUN_TEST_CPU_WITHOUT=avx2 "$R" "$OUT/fat-slice"
  t "x86_64 and x86_64h dylib, --unicorn" 64 "" "" "$R" --unicorn "$OUT/main-dylib"
  t "x86_64 and x86_64h dylib, missing features" 64 "" "" env MACHO_RUN_TEST_CPU_WITHOUT=avx2 "$R" "$OUT/main-dylib"
  t "i386 and x86_64h, missing features" 86 "" "" env MACHO_RUN_TEST_CPU_WITHOUT=avx2 "$R" "$OUT/fat-i386-h"
  t "i386 and x86_64h, missing features, --native" 86 "" "" env MACHO_RUN_TEST_CPU_WITHOUT=avx2 "$R" --native "$OUT/fat-i386-h"
  t "i386 and x86_64h, --unicorn" 86 "" "" "$R" --unicorn "$OUT/fat-i386-h"
  t "i386 and x86_64h, missing features, --arch x86_64h" 118 "" "$HMSG" env MACHO_RUN_TEST_CPU_WITHOUT=avx2,bmi2,fma "$R" --arch x86_64h "$OUT/fat-i386-h"
  t "x86_64h, missing features" 118 "" "$HMSG" env MACHO_RUN_TEST_CPU_WITHOUT=avx2,bmi2,fma "$R" "$OUT/x86_64h"
  t "x86_64h, missing features, quiet" 118 "" "$HMSG" env MACHO_RUN_QUIET=1 MACHO_RUN_TEST_CPU_WITHOUT=avx2,bmi2,fma "$R" "$OUT/x86_64h"
  t "x86_64h, missing features, --unicorn" 118 "" "$HMSG" env MACHO_RUN_TEST_CPU_WITHOUT=avx2,bmi2,fma "$R" --unicorn "$OUT/x86_64h"
  t "x86_64 and x86_64h, missing features" 0 $NATIVE "" env MACHO_RUN_TEST_CPU_WITHOUT=avx2 "$R" "$OUT/fat-h"
  t "x86_64h, missing LZCNT" 118 "" "~your CPU lacks LZCNT (Haswell" env MACHO_RUN_TEST_CPU_WITHOUT=lzcnt "$R" "$OUT/x86_64h"
fi

# The warning about missing arm64 features: macOS, Mac Catalyst and simulator programs.
if [ $HOST = aarch64 ]; then
  M=$OUT/arm64-macos
  V84="An ARMv8.4+ host CPU is recommended. Use --unicorn to emulate a compatible CPU (much slower)."
  NAMES="LSE, RCpc, RCpc2, DotProd, AES, PMULL, SHA1, SHA256, SHA3, SHA512, CRC32, RDM, FP16, FHM, FCMA, JSCVT, FRINTTS and FlagM"
  WARN="macho-run: Your CPU lacks $NAMES. macho-run emulates these instructions (slower).
$V84"
  W="env MACHO_RUN_TEST_CPU_WITHOUT=lse,rcpc,rcpc2,dotprod,aes,pmull,sha1,sha256,sha3,sha512,crc32,rdm,fp16,fhm,fcma,jscvt,frintts,flagm"
  has_all=1
  for f in atomics lrcpc ilrcpc asimddp aes pmull sha1 sha2 sha512 sha3 crc32 asimdrdm fphp asimdhp asimdfhm fcma jscvt \
    frint flagm; do
    grep -qw $f /proc/cpuinfo || has_all=0
  done
  if [ $has_all = 1 ]; then
    t "all features" 0 $NATIVE "" "$R" "$M"
    t "two missing features" 0 $NATIVE "macho-run: Your CPU lacks LSE and RCpc2. macho-run emulates these instructions (slower).
$V84" env MACHO_RUN_TEST_CPU_WITHOUT=rcpc2,lse "$R" "$M"
    t "missing optional features" 0 $NATIVE "macho-run: Your CPU lacks AES, SHA3, FP16 and FRINTTS. macho-run emulates these instructions (slower).
Use --unicorn to emulate a compatible CPU (much slower)." env MACHO_RUN_TEST_CPU_WITHOUT=aes,sha3,fp16,frintts "$R" "$M"
  fi
  t "missing features" 0 $NATIVE "$WARN" $W "$R" "$M"
  t "missing features, empty line before the output" 0 "$WARN

$NATIVE" "" sh -c '"$@" 2>&1' sh $W "$R" "$M"
  t "missing features, --native" 0 $NATIVE "$WARN" $W "$R" --native "$M"
  t "missing features, quiet" 0 $NATIVE "" $W MACHO_RUN_QUIET=1 "$R" "$M"
  t "missing features, --unicorn" 0 $UNI "" $W "$R" --unicorn "$M"
  t "missing features, iOS program" 0 $NATIVE "" $W "$R" "$OUT/arm64"
  t "warned once: spawn" 0 $NATIVE "$WARN" $W "$R" "$M" spawn "$M"
  t "warned once: fork and exec" 0 $NATIVE "$WARN" $W "$R" "$M" fork "$M"
  t "warned once: exec" 0 $NATIVE "$WARN" $W "$R" "$M" exec "$M"
  t "warned in a child" 0 $NATIVE "$WARN" $W "$R" "$OUT/arm64" spawn "$M"
fi

# SIGILL: a handler of the program takes it, else the loader says which instruction it was.
case $HOST in
x86_64 | i386)
  ILL="~program terminated by SIGILL: instruction bytes c5 fc ff c0"
  NEED="~program terminated by SIGILL: instruction bytes c5 fc ff c0 (needs AVX2)"
  W="env MACHO_RUN_TEST_CPU_WITHOUT=avx2";;
aarch64)
  # A reserved encoding, which is not emulated.
  ILL="~program terminated by SIGILL: instruction 0x2e008400 (--unicorn emulates a compatible CPU, much slower)";;
esac
# The armv7 program traps with a breakpoint instruction.
if [ $HOST != arm ]; then
for green in "" --green-threads; do
  t "sigill, handler $green" 7 handled "" "$R" $green "$P" sigill handler
  t "sigill $green" 111 "" "$ILL" "$R" $green "$P" sigill
  [ $HOST = aarch64 ] || t "sigill, missing feature $green" 111 "" "$NEED" $W "$R" $green "$P" sigill
  t "sigill, ignored $green" 111 "" "$ILL" "$R" $green "$P" sigill ignore
  t "sigill, blocked $green" 111 "" "$ILL" "$R" $green "$P" sigill block
done
fi

# Children choose the mode for their own file, --native and --unicorn pass on.
for how in spawn fork exec; do
  t "$how: child" 0 $NATIVE "" "$R" "$P" $how "$P"
  t "$how: child of another architecture" 0 $FOR "$FLINE" "$R" "$P" $how "$FOREIGN"
  t "$how: child of another architecture, quiet" 0 $FOR "" env MACHO_RUN_QUIET=1 "$R" "$P" $how "$FOREIGN"
  t "$how: child of another architecture, --clean-env" 0 $FOR "$FLINE" "$R" --clean-env "$P" $how "$FOREIGN"
  t "$how: --native child of another architecture" 118 "" "~--native runs" "$R" --native "$P" $how "$FOREIGN"
  t "$how: --unicorn child" 0 $UNI "" "$R" --unicorn "$P" $how "$P"
  t "$how: child of a program in Unicorn" 0 $NATIVE "$FLINE" "$R" "$FOREIGN" $how "$P"
  t "$how: grandchild of another architecture" 0 $FOR "$FLINE" "$R" "$FOREIGN" $how "$P" $how "$FOREIGN"
done

# The choice between dynarmic and Unicorn.
if [ $HOST = x86_64 ] && [ $DY = 0 ]; then
  t "no dynarmic: arm64" 0 Unicorn "$(unicorn "arm64 program on an x86_64 host")" "$R" "$OUT/arm64" brand
  t "no dynarmic: --dynarmic" 2 "" "~built without dynarmic" "$R" --dynarmic "$OUT/arm64"
elif [ $DY = 1 ]; then
  A64="arm64 program on an x86_64 host"
  DMSG=$(dynarmic "$A64") UMSG=$(unicorn "$A64")
  t "arm64 iOS" 0 dynarmic "$DMSG" "$R" "$OUT/arm64" brand
  t "arm64 macOS" 0 dynarmic "$DMSG" "$R" "$OUT/arm64-macos" brand
  t "arm64 dynamically linked" 0 dynarmic "$DMSG" "$R" "$OUT/dynamic" brand
  if [ -x "$OUT/arm64e" ]; then
    t "arm64e" 0 dynarmic "$(dynarmic "arm64e program on an x86_64 host")" "$R" "$OUT/arm64e" brand
    t "arm64e --dynarmic" 0 dynarmic "" "$R" --dynarmic "$OUT/arm64e" brand
    t "arm64e --dynarmic --no-ptrauth" 0 dynarmic "~pointer authentication is not performed" \
      "$R" --dynarmic --no-ptrauth "$OUT/arm64e" brand
    t "arm64e --unicorn" 0 Unicorn "" "$R" --unicorn "$OUT/arm64e" brand
  fi
  t "arm64_32" 0 dynarmic "$(dynarmic "arm64_32 program on an x86_64 host")" "$R" "$OUT/arm64_32" brand
  t "armv7" 0 Unicorn "$(unicorn "armv7 program on an x86_64 host")" "$R" "$OUT/armv7" brand
  t "arm64 --cpu" 0 Unicorn "$UMSG" "$R" --cpu max "$OUT/arm64" brand
  t "arm64 --check-align" 0 Unicorn "$UMSG" "$R" --check-align "$OUT/arm64" brand
  t "arm64 --max-insns" 0 Unicorn "$UMSG" "$R" --max-insns 100000000 "$OUT/arm64" brand
  t "arm64 with real threads" 0 $NATIVE "" "$R" --dynarmic "$OUT/arm64"
  t "arm64 --green-threads" 0 $UNI "" "$R" --dynarmic --green-threads "$OUT/arm64"
  t "arm64 --slice" 0 dynarmic "$DMSG" "$R" --slice 1000 "$OUT/arm64" brand
  : > "$OUT/gdb.err"; "$R" --gdb 0 "$OUT/arm64" > /dev/null 2> "$OUT/gdb.err" & pid=$!
  for i in $(seq 100); do grep -q "waiting for a debugger" "$OUT/gdb.err" && break; sleep 0.1; done
  kill $pid 2> /dev/null; wait $pid 2> /dev/null
  n=$((n+1))
  [ "$(head -n 1 "$OUT/gdb.err")" = "$UMSG" ] || { fail=$((fail+1)); echo "FAIL arm64 --gdb: $(cat "$OUT/gdb.err")"; }
  # Without --slice, the x86_64 slice runs natively.
  t "universal, --slice" 8 "" "$(dynarmic "--slice needs an emulator")" "$R" --slice 1000 "$OUT/fat64"
  t "arm64 --unicorn" 0 Unicorn "" "$R" --unicorn "$OUT/arm64" brand
  t "arm64 --dynarmic" 0 dynarmic "" "$R" --dynarmic "$OUT/arm64" brand
  t "arm64_32 --dynarmic" 0 dynarmic "" "$R" --dynarmic "$OUT/arm64_32" brand
  t "armv7 --dynarmic" 118 "" "~--dynarmic runs only arm64 and arm64_32" "$R" --dynarmic "$OUT/armv7" brand
  t "arm64 MACHO_RUN_QUIET=1" 0 dynarmic "" env MACHO_RUN_QUIET=1 "$R" "$OUT/arm64" brand
  t "arm64 MACHO_RUN_UNICORN=1 without binfmt" 0 dynarmic "$DMSG" env MACHO_RUN_UNICORN=1 "$R" "$OUT/arm64" brand
  t "no 64 TB of address space" 0 Unicorn "$UMSG" bash -c 'ulimit -v 33554432; exec "$@"' sh "$R" "$OUT/arm64" brand
  for s in asan lsan tsan asan-dylib; do
    t "arm64 with $s" 0 Unicorn "$UMSG" "$R" "$OUT/$s" brand
  done
  t "binfmt: arm64" 0 dynarmic "$(dynarmic "$A64" MACHO_RUN_UNICORN=1)" "$BF" "$OUT/arm64" prog brand
  t "binfmt: arm64, MACHO_RUN_UNICORN=1" 0 Unicorn "" env MACHO_RUN_UNICORN=1 "$BF" "$OUT/arm64" prog brand
  t "binfmt: child of a native program" 0 dynarmic "$(dynarmic "$A64" MACHO_RUN_UNICORN=1)" \
    "$BF" "$P" prog spawn "$OUT/arm64" brand

  for how in spawn fork exec; do
    t "$how: arm64 child of arm64" 0 dynarmic "$DMSG" "$R" "$OUT/arm64" $how "$OUT/arm64" brand
    t "$how: --unicorn, arm64 child" 0 Unicorn "" "$R" --unicorn "$OUT/arm64" $how "$OUT/arm64" brand
    t "$how: --dynarmic, arm64 child" 0 dynarmic "" "$R" --dynarmic "$OUT/arm64" $how "$OUT/arm64" brand
    # The program with a sanitizer runs in Unicorn.
    t "$how: Unicorn child of arm64" 0 Unicorn "$DMSG
$UMSG" "$R" "$OUT/arm64" $how "$OUT/asan" brand
    t "$how: arm64 child of a program in Unicorn" 0 dynarmic "$UMSG
$DMSG" "$R" "$OUT/asan" $how "$OUT/arm64" brand
    t "$how: arm64 grandchild through Unicorn" 0 dynarmic "$DMSG
$UMSG" "$R" "$OUT/arm64" $how "$OUT/asan" $how "$OUT/arm64" brand
    t "$how: --dynarmic, armv7 child" 118 "" "~--dynarmic runs only arm64" "$R" --dynarmic "$OUT/arm64" $how "$OUT/armv7" brand
    t "$how: armv7 child, MACHO_RUN_QUIET=1, --clean-env" 0 Unicorn "" env MACHO_RUN_QUIET=1 "$R" --clean-env \
      "$OUT/arm64" $how "$OUT/armv7" brand
    t "$how: arm64_32 child of arm64" 0 dynarmic "$DMSG" "$R" "$OUT/arm64" $how "$OUT/arm64_32" brand
  done

  # The hint after a fault: it is the last line of standard error, or not there.
  HINT="macho-run: the program ran in dynarmic $COMMIT (experimental). If it crashes or gives wrong results, try"
  hint() { # yes|no|binfmt description exit-code command...
    local want=$1 name=$2 code=$3 rc last ok=1; shift 3
    n=$((n+1))
    timeout 60 "$@" > "$OUT/out" 2> "$OUT/err"; rc=$?
    last=$(tail -n 1 "$OUT/err")
    [ $rc = "$code" ] || ok=0
    case $want in
      yes) [ "$last" = "$HINT --unicorn." ] || ok=0;;
      binfmt) [ "$last" = "$HINT MACHO_RUN_UNICORN=1." ] || ok=0;;
      no) ! grep -q "the program ran in dynarmic" "$OUT/err" || ok=0;;
    esac
    if [ $ok = 1 ]; then [ $VERBOSE = 0 ] || echo "ok   $name"
    else fail=$((fail+1)); echo "FAIL $name: exit $rc, expected $code"; echo "  stderr: $(cat "$OUT/err")"; fi
  }
  hint yes "hint: illegal instruction" 111 "$R" "$OUT/arm64" sigill
  hint yes "hint: memory fault" 113 "$R" "$OUT/arm64" segv
  hint yes "hint: in a child of a native program" 139 "$R" "$P" spawn "$OUT/arm64" segv
  hint binfmt "hint: binfmt" 113 "$BF" "$OUT/arm64" prog segv
  hint no "no hint: handler" 7 "$R" "$OUT/arm64" sigill handler
  hint no "no hint: abort" 134 "$R" "$OUT/arm64" abort
  hint no "no hint: --dynarmic" 113 "$R" --dynarmic "$OUT/arm64" segv
  hint no "no hint: --unicorn" 113 "$R" --unicorn "$OUT/arm64" segv
  hint no "no hint: MACHO_RUN_QUIET=1" 113 env MACHO_RUN_QUIET=1 "$R" "$OUT/arm64" segv
  hint no "no hint: quiet child, --clean-env" 139 env MACHO_RUN_QUIET=1 "$R" --clean-env "$P" spawn "$OUT/arm64" segv
fi

# The environment.
t "environment of the host" 0 "FOO=host
mrun=0" "" env -i FOO=host "$R" "$P" env FOO
t "--env replaces and adds" 0 "FOO=x
NEW=1
mrun=0" "" env -i FOO=host "$R" --env FOO=x --env NEW=1 "$P" env FOO NEW
t "--clean-env" 0 "FOO unset
NEW=1
mrun=0" "" env FOO=host "$R" --clean-env --env NEW=1 "$P" env FOO NEW
t "environment under --unicorn" 0 "FOO=host
mrun=0" "" env -i FOO=host "$R" --unicorn "$P" env FOO
t "--host-env is gone" 2 "" "~unrecognized arguments: --host-env" "$R" --host-env "$P"
for how in spawn fork exec; do
  t "$how: environment of a child" 0 "FOO=host
NEW=1
mrun=0" "" env -i FOO=host "$R" --env NEW=1 "$P" $how "$P" env FOO NEW
  t "$how: environment of a child, --clean-env" 0 "FOO unset
NEW=1
mrun=0" "" env FOO=host "$R" --clean-env --env NEW=1 "$P" $how "$P" env FOO NEW
done
t "environment that the parent gives" 0 "FOO unset
SPAWNED=1
mrun=0" "" env FOO=host "$R" "$P" spawn-env "$P" env FOO SPAWNED

# The colors of the messages on a terminal.
MACOS= ARM64E=
[ $HOST != aarch64 ] || MACOS=$OUT/arm64-macos
[ ! -x "$OUT/arm64e" ] || ARM64E=$OUT/arm64e
n=$((n+1))
python3 "$B/tests/color.py" "$R" "$P" "$FOREIGN" "$MACOS" "$ARM64E" || fail=$((fail+1))

echo "mode: $n checks, $fail failed"
[ $fail = 0 ]
