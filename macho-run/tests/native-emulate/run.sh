#!/usr/bin/env bash
# The arm64 instructions that the native mode knows: the decoder (src/native-runner/insn-aarch64.h), on every host.
. "$(dirname "$0")/../../env.sh"
S=$B/tests/native-emulate
OUT=$TMPDIR/native-emulate; mkdir -p "$OUT"
WARN="-Wall -Wextra -Werror"
fail=0
run() { # name command...
  local name=$1; shift
  if "$@" > "$OUT/$name.log" 2>&1; then echo "ok   $name"; else fail=1; echo "FAIL $name"; cat "$OUT/$name.log"; fi
}
"$CLANG_DIR/clang" -std=c99 -O2 $WARN "$S/decode.c" -o "$OUT/decode-c" &&
  "$CLANG_DIR/clang++" -std=c++14 -O2 $WARN -x c++ "$S/decode.c" -o "$OUT/decode-cxx" ||
  { echo "native-emulate: cannot build the decoder test"; exit 1; }
run decode-c "$OUT/decode-c"
run decode-cxx "$OUT/decode-cxx"
exit $fail
