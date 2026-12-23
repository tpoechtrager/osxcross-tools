#!/usr/bin/env bash
# The arm64 instructions that the native mode knows: the decoder (src/native-runner/insn-aarch64.h) on every host, and on
# aarch64 Linux the emulation (emulate-aarch64.c) against those instructions that the CPU has, against stored checksums, and its
# memory order, and the code that replaces instructions (patch-aarch64.c) against the emulation.
# Without env.sh, which looks for an SDK.
B=$(cd "$(dirname "$0")/../.." && pwd)
CLANG_DIR=${CLANG_DIR:-$(dirname "$(command -v clang)")}
TMPDIR=${MACHO_RUN_TMP:-$B/tmp}
S=$B/tests/native-emulate
OUT=$TMPDIR/native-emulate; mkdir -p "$OUT"
WARN="-Wall -Wextra -Werror"
fail=0
run() { # name command...
  local name=$1; shift
  if "$@" > "$OUT/$name.log" 2>&1; then echo "ok   $name"; else fail=1; echo "FAIL $name"; cat "$OUT/$name.log"; fi
}
"$CLANG_DIR/clang" -std=c99 -O2 $WARN "$S/decode.c" -o "$OUT/decode" ||
  { echo "native-emulate: cannot build the decoder test"; exit 1; }
run decode "$OUT/decode"
if [ "$(uname -sm)" = "Linux aarch64" ]; then
  R=$B/src/native-runner
  EMULATION=("$R/emulate-aarch64.c" "$R/access-aarch64.S" "$R/emulate-float-aarch64.c" "$R/float-aarch64.S"
    "$R/emulate-half-aarch64.c" "$R/emulate-crypto-aarch64.c" "$R/emulate-system-aarch64.c")
  PATCH=("$R/patch-aarch64.c" "${EMULATION[@]}")
  "$CLANG_DIR/clang" -std=c11 -O2 $WARN "$S/emulate.c" "$S/run-insn-aarch64.S" "${EMULATION[@]}" -o "$OUT/emulate" &&
    "$CLANG_DIR/clang" -std=c11 -O2 $WARN -pthread "$S/order.c" "${PATCH[@]}" -o "$OUT/order" &&
    "$CLANG_DIR/clang" -std=c11 -O2 $WARN -pthread "$S/patch.c" "${PATCH[@]}" -o "$OUT/patch" ||
    { echo "native-emulate: cannot build the tests of the emulation"; exit 1; }
  run emulate "$OUT/emulate" 20000
  run emulate-checksum "$OUT/emulate" --checksum
  run emulate-all "$OUT/emulate" --all 251
  run order "$OUT/order"
  run patch "$OUT/patch"
  skipped=$(grep -c skipped "$OUT/emulate.log")
  [ "$skipped" = 0 ] || echo "limit native-emulate: the CPU lacks the instructions of $skipped groups. emulate-checksum has" \
    "checked those without access to memory, the others are not checked."
  grep -h skipped "$OUT/order.log"
fi
exit $fail
