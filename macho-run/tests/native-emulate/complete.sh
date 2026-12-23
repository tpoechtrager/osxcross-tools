#!/usr/bin/env bash
# complete.sh [GROUP]: whether the decoder of the native mode knows exactly the instructions of RDM, FP16, FHM, FCMA,
# JSCVT, AES, PMULL, SHA1, SHA256, SHA3, SHA512 and FRINTTS, or of one of them (rdm, fp16, ...). llvm-mc (LLVM_MC, else from the PATH) is the reference, see complete.c.
# Takes a few seconds and some 100 MB in MACHO_RUN_TMP, so it is not part of run.sh.
set -e
B=$(cd "$(dirname "$0")/../.." && pwd)
CLANG_DIR=${CLANG_DIR:-$(dirname "$(command -v clang)")}
LLVM_MC=${LLVM_MC:-llvm-mc}
OUT=${MACHO_RUN_TMP:-$B/tmp}/native-emulate/complete
mkdir -p "$OUT"
"$CLANG_DIR/clang" -std=c99 -O2 -Wall -Wextra -Werror -D_DEFAULT_SOURCE "$B/tests/native-emulate/complete.c" -o "$OUT/complete"
PARTS=${PARTS:-4}
disassemble() { # part name features
  "$OUT/complete" gen "$1" "$PARTS" |
    "$LLVM_MC" --disassemble --show-encoding -triple=aarch64 -mattr="$3" > "$OUT/$2.$1" 2>/dev/null
}
for ((i = 0; i < PARTS; i++)); do
  disassemble "$i" with +v8a,+neon,+rdm,+fullfp16,+fp16fml,+complxnum,+jsconv,+aes,+sha2,+sha3,+fptoint &
  disassemble "$i" without +v8a,+neon &
done
wait
for name in with without; do
  for ((i = 0; i < PARTS; i++)); do cat "$OUT/$name.$i"; rm "$OUT/$name.$i"; done > "$OUT/$name"
done
status=0
"$OUT/complete" check "${1:-}" "$OUT/with" "$OUT/without" || status=$?
rm "$OUT/with" "$OUT/without"
exit $status
