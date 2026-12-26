#!/usr/bin/env bash
# Tests of the dynarmic backend that selftest.sh does not have: faults (faults.c), the options that it refuses, pointer
# authentication (ptrauth.c, with the runtime arm64e-macos), threads that change the code or the memory of others
# (code.c), threads that end while others look at them (ended.c), the order of memory accesses between threads
# (litmus.c), the rules of the Makefile that fetch for dynarmic (build-rules.sh), and the results of arm64 instructions
# compared with those under Unicorn: each instruction of gen-insns.py on its own and random sequences of them, with
# operands from a fixed seed. Takes about a minute.
# Run: tests/dynarmic/run.sh [seed [sequences]]. Needs a loader with dynarmic (make DYNARMIC=1) and the runtime
# arm64-macos. MACHO_RUN_LOADER is another loader to test.
#
# insns.c and the generated file also build on an arm64 Linux host (cc insns.c insns.S). Its output shows which side
# is right.
export MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh" || exit
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # of dynarmic, not that of the user
R=${MACHO_RUN_LOADER:-macho-run}; case $R in /*) ;; *) R=$B/$R;; esac
OUT=${DYNARMIC_OUT:-$TMPDIR/dynarmic}; mkdir -p "$OUT"
case $("$R" --dynarmic 2>&1) in *"without dynarmic"*) echo "dynarmic: skipped, $R has no dynarmic"; exit 0;; esac
why=$("$B/tests/have-runtime.sh" arm64:macos) || { echo "dynarmic: skipped, $why"; exit 0; }

fail=0
"$B/tests/dynarmic/build-rules.sh" || fail=1
for p in faults code ended litmus; do
  "$B/tests/clang-ref" -O1 -c "$B/tests/dynarmic/$p.c" -o "$OUT/$p.o" &&
    "$B/tests/link-static" -o "$OUT/$p" "$OUT/$p.o" || exit 1
done
run() { # options...
  "$R" --dynarmic --clean-env --timeout 120 "$@" > "$OUT/out" || { echo "FAIL $*: exit $?"; cat "$OUT/out"; fail=1; }
}
run "$OUT/faults" no-flags
run --green-threads "$OUT/faults"
run "$OUT/code" 1000
run --green-threads "$OUT/code" 300 green
# The space for translations fills up, and all of them are dropped: that needs about 24 MB of translations. 2000
# functions of new code make much more than that; their number in a given time depends on the machine and its load.
MACHO_RUN_TEST_CODE_SIZE=32 MACHO_RUN_TEST_STATS=1 "$R" --dynarmic --clean-env --timeout 180 "$OUT/code" 1000 2000 \
  > "$OUT/out" 2>&1 && grep -q 'translations dropped: [1-9]' "$OUT/out" ||
  { echo "FAIL code, small space for translations"; grep -v '^macho-run: ended' "$OUT/out"; fail=1; }
run "$OUT/litmus" 50
MACHO_RUN_TEST_STATS=1 "$R" --dynarmic --clean-env --timeout 120 "$OUT/ended" > "$OUT/out" 2>&1 &&
  ! grep -q 'ended threads kept: [1-9]' "$OUT/out" && grep -q 'ended threads kept: 0,' "$OUT/out" ||
  { echo "FAIL ended: threads that have ended are kept"; sort "$OUT/out" | uniq -c; fail=1; }

refused() { # text options...
  local text=$1 out; shift
  out=$("$R" --dynarmic "$@" "$OUT/faults" 2>&1) && { echo "FAIL $*: accepted"; fail=1; }
  case $out in *"$text"*) ;; *) echo "FAIL $*: $out"; fail=1;; esac
}
for o in "--gdb 0" --check-align "--cpu max" "--max-insns 5"; do refused "${o%% *} needs Unicorn" $o; done
refused "mutually exclusive" --unicorn
refused "mutually exclusive" --native
for a in armv7 x86_64; do # a program with only a header
  python3 - "$OUT/$a" $a <<'PY'
import struct, sys
kinds = {"armv7": (12, 9), "x86_64": (0x1000007, 3)}
wide = sys.argv[2] == "x86_64"
open(sys.argv[1], "wb").write(struct.pack("<7I", 0xfeedfacf if wide else 0xfeedface, *kinds[sys.argv[2]], 2, 0, 0, 0) + bytes(4096))
PY
  out=$("$R" --dynarmic "$OUT/$a" 2>&1); rc=$?
  case $rc:$out in "118:"*"$a program, --dynarmic runs only arm64"*) ;; *) echo "FAIL $a: exit $rc: $out"; fail=1;; esac
done

# Pointer authentication, as an arm64e program.
if why=$("$B/tests/have-runtime.sh" arm64e:macos); then
  (
    export MACHO_RUN_ARCH=arm64e
    unset MACHO_RUN_TARGET MACHO_RUN_VERSION_MIN
    "$B/tests/clang-ref" -O1 -c "$B/tests/dynarmic/ptrauth.c" -o "$OUT/ptrauth.o" &&
      "$B/tests/link-static" -o "$OUT/ptrauth" "$OUT/ptrauth.o"
  ) || exit 1
  run "$OUT/ptrauth" loads
  for m in unicorn dynarmic; do
    "$R" --$m --clean-env --timeout 60 "$OUT/ptrauth" > "$OUT/ptrauth-$m.txt" || { echo "FAIL ptrauth, $m: exit $?"; fail=1; }
  done
  diff "$OUT/ptrauth-unicorn.txt" "$OUT/ptrauth-dynarmic.txt" || { echo "FAIL ptrauth: other results than under Unicorn"; fail=1; }
else
  echo "dynarmic: pointer authentication skipped, $why"
fi

python3 "$B/tests/dynarmic/gen-insns.py" "$OUT/insns.S" "${1:-1}" "${2:-8000}" &&
  "$B/tests/clang-ref" -O1 -c "$B/tests/dynarmic/insns.c" -o "$OUT/insns.o" &&
  "$CLANG_DIR/clang" -target arm64-apple-macos12 -c "$OUT/insns.S" -o "$OUT/insns-asm.o" &&
  "$B/tests/link-static" -o "$OUT/insns" "$OUT/insns.o" "$OUT/insns-asm.o" || exit 1

for m in unicorn dynarmic; do
  "$R" --$m --clean-env "$OUT/insns" > "$OUT/$m.txt" || { echo "FAIL $m: exit $?"; exit 1; } &
  pids="$pids $!"
done
for p in $pids; do wait "$p" || exit 1; done

# Differences that are known, see docs/development/loader/dynarmic.md. FPSR: only counted.
paste -d '\t' "$OUT/unicorn.txt" "$OUT/dynarmic.txt" | awk -F '\t' '
function known(name, mode, undefined) {
  if (undefined) return name ~ /\.[48]h|^(scvtf|fmaxn?m?v|fminn?m?v|fmaxv|fminv) h0|^fml[as]l|^sqrdml|^sqdml[as]l/
  # Results next to the smallest normal number, which Arm flushes to zero before rounding and x86 after it.
  if (name ~ /^sequence/ && (mode == "fz" || mode == "fz-dn-up")) return ++tiny <= 10
  return name ~ /^f[a-z]+ h/            # half precision: signaling NaNs, FZ16 and AHP are wrong in dynarmic
}
{
  split($1, u, " "); split($2, d, " "); name = $1; sub(/^[^ ]+ [^ ]+ [^ ]+ [^ ]+ /, "", name); n++
  if (u[4] != d[4] && d[3] != "undefined") fpsr++
  if (u[3] == d[3]) next
  if (known(name, u[2], d[3] == "undefined")) { skipped++; next }
  bad++; print "FAIL " u[1] " " u[2] ": " name (d[3] == "undefined" ? ": undefined under dynarmic" : "")
}
END {
  printf "dynarmic: %d comparisons, %d failed, %d known differences, FPSR differs in %d\n", n, bad, skipped, fpsr
  exit !n || bad > 0
}' || fail=1
exit $fail
