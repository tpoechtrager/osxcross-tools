#!/usr/bin/env bash
# The messages of the native mode between the loader and the helper, on every host. Without env.sh, which looks for an SDK.
B=$(cd "$(dirname "$0")/../.." && pwd)
CLANG_DIR=${CLANG_DIR:-$(dirname "$(command -v clang)")}
TMPDIR=${MACHO_RUN_TMP:-$B/tmp}
S=$B/tests/native-messages
OUT=$TMPDIR/native-messages; mkdir -p "$OUT"
"$CLANG_DIR/clang++" -std=c++14 -O2 -Wall -Wextra -Werror "$S/split.cpp" -o "$OUT/split" ||
  { echo "native-messages: cannot build the test"; exit 1; }
fail=0
if "$OUT/split" > "$OUT/split.log" 2>&1; then echo "ok   split"; else fail=1; echo "FAIL split"; head -20 "$OUT/split.log"; fi
# The helpers of this machine, when they are built.
case $(uname -sm) in
  "Linux x86_64") HELPERS="x86_64 i386" ;;
  "Linux aarch64") HELPERS="arm64 arm" ;;
  *) HELPERS= ;;
esac
for a in $HELPERS; do
  h=${NATIVE_OUT:-$B/build/native-runner}/$a
  if [ ! -x "$h" ]; then echo "limit native-messages: no $a helper"; continue; fi
  if "$S/helper.py" "$h" $a > "$OUT/$a.log" 2>&1; then echo "ok   helper $a"; else fail=1; echo "FAIL helper $a"; cat "$OUT/$a.log"; fi
done
exit $fail
