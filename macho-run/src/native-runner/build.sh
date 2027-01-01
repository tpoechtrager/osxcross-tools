#!/usr/bin/env bash
# Build the helpers of macho-run --native that this machine can run into build/native-runner/: x86_64 and i386, or arm64
# and arm (32-bit ARM). Static, no libc. Needs Clang with these targets and GNU ld or ld.lld (CC and LD select others).
# NATIVE_ARCHS="arm arm64" builds these instead; for the architecture of another machine, LD=ld.lld links them.
# NATIVE_OUT is another output directory. The addresses must match Area32 and Area64 in src/loader/cpu/native/native.cpp.
set -e
D=$(cd "$(dirname "$0")" && pwd)
OUT=${NATIVE_OUT:-$D/../../build/native-runner}
if [ -z "$NATIVE_ARCHS" ]; then
  case $(uname -m) in
    x86_64 | amd64) NATIVE_ARCHS="x86_64 i386" ;;
    i?86) NATIVE_ARCHS=i386 ;;
    aarch64 | arm64) NATIVE_ARCHS="arm64 arm" ;;
    arm*) NATIVE_ARCHS=arm ;;
    *) echo "native-runner: skipped, no native mode on $(uname -m)"; exit 0 ;;
  esac
fi
mkdir -p "$OUT"
# The names of before: a build directory of then must not keep them.
rm -f "$OUT"/helper32 "$OUT"/helper64 "$OUT"/helper-x86_64 "$OUT"/helper-i386
CC=${CC:-clang}
LD=${LD:-ld}
LDFLAGS="-z max-page-size=4096 -z norelro"
# The one segment of the helpers is writable and executable on purpose. GNU ld warns about that since 2.39.
if $LD --help 2>/dev/null | grep -q -e --no-warn-rwx-segments; then LDFLAGS="$LDFLAGS --no-warn-rwx-segments"; fi
T=$(mktemp -d)
trap 'rm -rf "${T:?}"' EXIT
C="-static -nostdlib -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -O2"
# V=0 prints a line per helper instead of the commands.
run() {
  [ "${V:-1}" = 0 ] || echo "$*"
  "$@"
}
build() { # name target emulation base flags, then the sources of the architecture
  local name=$1 target=$2 emulation=$3 base=$4 flags=$5 src objs=(); shift 5
  for src in "$@" messages.c threads.c context.c traps.c faults.c helper.c; do
    run $CC -target "$target" $C $flags -c "$D/$src" -o "$T/$src.o"
    objs+=("$T/$src.o")
  done
  [ "${V:-1}" != 0 ] || echo "  LD $name"
  run $LD -m "$emulation" --defsym BASE="$base" -T "$D/helper.ld" $LDFLAGS -o "$OUT/$name" "${objs[@]}"
}
build_arm() {
  build arm armv7a-linux-gnueabihf armelf_linux_eabi 0xa0000000 "-marm -mfpu=none -mfloat-abi=soft -fno-pic" helper-arm.S
}
build_arm64() {
  # No signed return addresses: the helper switches the keys off for arm64e programs.
  local flags="-mgeneral-regs-only -mbranch-protection=none"
  # A compiler that defaults to outline atomics (Clang on Arch Linux ARM) calls __aarch64_swp4_acq and the like,
  # which live in libgcc or compiler-rt and are not linked here.
  $CC -target aarch64-linux-gnu -mno-outline-atomics -Werror -x c -c /dev/null -o "$T/probe.o" 2>/dev/null &&
    flags="$flags -mno-outline-atomics"
  build arm64 aarch64-linux-gnu aarch64linux 0x4000000000 "$flags" helper-aarch64.S access-aarch64.S \
    emulate-aarch64.c emulate-float-aarch64.c float-aarch64.S emulate-half-aarch64.c emulate-crypto-aarch64.c \
    emulate-system-aarch64.c patch-aarch64.c
}
build_x86_64() {
  build x86_64 x86_64-linux-gnu elf_x86_64 0x4000000000 "-mno-sse -mno-red-zone -fpie" helper-x86_64.S
}
build_i386() {
  build i386 i386-linux-gnu elf_i386 0xa0000000 "-mno-sse -mno-mmx -fno-pic" helper-i386.S
}
for a in $NATIVE_ARCHS; do
  case $a in
    arm | arm64 | x86_64 | i386) "build_$a" ;;
    *) echo "native-runner: unknown architecture in NATIVE_ARCHS: $a" >&2; exit 1 ;;
  esac
done
