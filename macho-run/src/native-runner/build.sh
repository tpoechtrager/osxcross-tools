#!/usr/bin/env bash
# Build the helpers of macho-run --native into build/native-runner/: arm (32-bit ARM Linux), arm64
# (aarch64), x86_64 and i386. Static, no libc. Needs Clang with these targets and ld.lld; run it on
# any host (override CC and LD if needed; NATIVE_OUT is another output directory). The addresses must match AREA32 and AREA64 in src/loader/cpu/native/native.cpp.
set -e
D=$(cd "$(dirname "$0")" && pwd)
OUT=${NATIVE_OUT:-$D/../../build/native-runner}
mkdir -p "$OUT"
# The names of before: a build directory of then must not keep them.
rm -f "$OUT"/helper32 "$OUT"/helper64 "$OUT"/helper-x86_64 "$OUT"/helper-i386
CC=${CC:-clang}
LD=${LD:-ld.lld}
T=$(mktemp -d)
trap 'rm -rf "${T:?}"' EXIT
C="-static -nostdlib -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -O2"
# V=0 prints a line per helper instead of the commands.
run() {
  [ "${V:-1}" = 0 ] || echo "$*"
  "$@"
}
build() { # name target base flags sources besides helper.c
  local name=$1 target=$2 base=$3 flags=$4 src objs=(); shift 4
  for src in "$@" helper.c; do
    run $CC -target "$target" $C $flags -c "$D/$src" -o "$T/$src.o"
    objs+=("$T/$src.o")
  done
  [ "${V:-1}" != 0 ] || echo "  LD $name"
  run $LD --defsym BASE="$base" -T "$D/helper.ld" -z max-page-size=4096 -z norelro -o "$OUT/$name" "${objs[@]}"
}
build arm armv7a-linux-gnueabihf 0xa0000000 "-marm -mfpu=none -mfloat-abi=soft -fno-pic" helper-arm.S
# A compiler that defaults to outline atomics (Clang on Arch Linux ARM) calls __aarch64_swp4_acq and the like,
# which live in libgcc or compiler-rt and are not linked here.
# No signed return addresses: the helper switches the keys off for arm64e programs.
A64="-mgeneral-regs-only -mbranch-protection=none"
$CC -target aarch64-linux-gnu -mno-outline-atomics -Werror -x c -c /dev/null -o "$T/probe.o" 2>/dev/null &&
  A64="$A64 -mno-outline-atomics"
build arm64 aarch64-linux-gnu 0x4000000000 "$A64" helper-aarch64.S access-aarch64.S emulate-aarch64.c \
  emulate-float-aarch64.c float-aarch64.S emulate-half-aarch64.c emulate-crypto-aarch64.c emulate-system-aarch64.c \
  patch-aarch64.c
build x86_64 x86_64-linux-gnu 0x4000000000 "-mno-sse -mno-red-zone -fpie" helper-x86_64.S
build i386 i386-linux-gnu 0xa0000000 "-mno-sse -mno-mmx -fno-pic" helper-i386.S
