#!/usr/bin/env bash
# The messages of the native mode between the loader and the helper, on every host. Without env.sh, which looks for an SDK.
B=$(cd "$(dirname "$0")/../.." && pwd)
CLANG_DIR=${CLANG_DIR:-$(dirname "$(command -v clang)")}
TMPDIR=${MACHO_RUN_TMP:-$B/tmp}
S=$B/tests/native-messages
OUT=$TMPDIR/native-messages; mkdir -p "$OUT"
"$CLANG_DIR/clang++" -std=c++14 -O2 -Wall -Wextra -Werror "$S/split.cpp" -o "$OUT/split" ||
  { echo "native-messages: cannot build the test"; exit 1; }
if "$OUT/split" > "$OUT/split.log" 2>&1; then echo "ok   split"; else echo "FAIL split"; head -20 "$OUT/split.log"; exit 1; fi
