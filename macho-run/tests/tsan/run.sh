#!/usr/bin/env bash
# ThreadSanitizer in the emulator: programs built with -fsanitize=thread (LLVM's runtime dylib next to the program) give
# the reports that the same binary gives on macOS, and programs without a race give none.
# Run: MACHO_RUN_ARCH=x86_64|arm64 tests/tsan/run.sh [-v] [-n COUNT] [id ...]
#
# TESTS lists the programs. The report is reduced by normalize.py and compared with <id>.expected, together with the
# exit status and stdout.
#   -n COUNT                run every program COUNT times (TSan needs memory at fixed addresses, and Linux chooses its
#                           addresses at random: a conflict shows in some of the starts only)
#   --gen-expected HOST     build, run on a Mac by ssh (directory ~/macho-run-tsan-tests) and write the .expected files.
#                           Only for x86_64: the binary of the PC runs on the Mac.
# Native mode (--native) is the default, MACHO_RUN_NATIVE=0 selects Unicorn. TSAN_RT is the runtime dylib (default: that
# of the LLVM of clang). Without the runtime or an SDK the script says "skipped" and succeeds.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-x86_64} MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh"
A=$B/tests/tsan
[ -d "$TMPDIR/cctools/lib" ] && export LD_LIBRARY_PATH=$TMPDIR/cctools/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}   # libtapi of ld64
MACHO_RUN_LOADER=${MACHO_RUN_LOADER:-macho-run}; case $MACHO_RUN_LOADER in /*) ;; *) MACHO_RUN_LOADER=$B/$MACHO_RUN_LOADER;; esac
OUT=${TSAN_OUT:-$TMPDIR/tsan-$MACHO_RUN_ARCH}
MACHOST=; VERBOSE=0; COUNT=1
while [ $# -gt 0 ]; do
  case $1 in
    -v) VERBOSE=1; shift;;
    -n) COUNT=$2; shift 2;;
    --gen-expected) MACHOST=$2; shift 2; [ -n "$MACHOST" ] || { echo "tsan: --gen-expected needs a host"; exit 2; };;
    *) break;;
  esac
done
ONLY=" $* "
RT_TSAN=${TSAN_RT:-$(ls "$CLANG_DIR"/../lib/clang/*/lib/darwin/libclang_rt.tsan_osx_dynamic.dylib 2>/dev/null | tail -1)}
SYMBOLIZER=$CLANG_DIR/llvm-symbolizer
[ -x "$SYMBOLIZER" ] || SYMBOLIZER=$(command -v llvm-symbolizer)
[ -f "$RT_TSAN" ] || { echo "tsan: skipped, no libclang_rt.tsan_osx_dynamic.dylib (TSAN_RT)"; exit 0; }
[ -d "$SDK" ] || { echo "tsan: $MACHO_RUN_ARCH skipped, no SDK"; exit 0; }
[ -x "$LD" ] || { echo "tsan: skipped, no ld64"; exit 0; }
NATIVE_OPT=--unicorn; [ "${MACHO_RUN_NATIVE:-1}" = 1 ] && NATIVE_OPT=--native
mkdir -p "$OUT"; cp "$RT_TSAN" "$OUT/"
fail=0; n=0
ids() {
  local id
  for id in $(awk '!/^#/ && NF {print $1}' "$A/TESTS"); do
    if [ "$ONLY" = "  " ] || [[ $ONLY == *" $id "* ]]; then echo "$id"; fi
  done
}
field() { awk -v id="$1" '$1 == id {print}' "$A/TESTS"; }   # the line of a test
build() { # id: compile and link (and dsymutil)
  local id=$1 line src cc=() opts=() t
  line=$(field "$id"); set -- $line; src=$2; shift 2
  for t; do case $t in -*) opts+=("$t");; esac; done
  case $src in
    *.cpp) cc=("$CLANG_DIR/clang" --driver-mode=g++ -std=c++17);;
    *) cc=("$CLANG_DIR/clang" -fblocks);;
  esac
  # The object file stays: dsymutil reads the debug information from it (the debug map of the link).
  cc+=(-target $MACHO_RUN_ARCH-apple-macos13.0 -isysroot "$SDK" -Wno-incompatible-sysroot -fsanitize=thread)
  "${cc[@]}" -O0 -g -fno-omit-frame-pointer "${opts[@]}" -c "$A/$src" -o "$OUT/$id.o" > "$OUT/$id.cc.log" 2>&1 \
    && "${cc[@]}" -fuse-ld="$LD" "$OUT/$id.o" -o "$OUT/$id" -Wl,-rpath,@executable_path >> "$OUT/$id.cc.log" 2>&1 || return 1
  "$CLANG_DIR/dsymutil" "$OUT/$id" -o "$OUT/$id.dSYM" >> "$OUT/$id.cc.log" 2>&1
}
envs() { # id: the VAR=value words of the test
  local t; set -- $(field "$1"); shift 2
  for t; do case $t in -*) ;; *=*) echo "$t";; esac; done
}
render() { # id: the exit status, stdout and the normalized report of a run in $OUT/$id.{rc,out,err}
  echo "exit $(cat "$OUT/$1.rc")"
  echo "--- stdout"
  cat "$OUT/$1.out"
  echo "--- stderr"
  python3 -I "$A/normalize.py" "$1" < "$OUT/$1.err"
}
built=()
for id in $(ids); do
  if build "$id"; then built+=("$id")
  else echo "FAIL $id: does not build (see $OUT/$id.cc.log)"; fail=$((fail+1)); n=$((n+1)); fi
done
if [ -n "$MACHOST" ]; then
  [ $MACHO_RUN_ARCH = x86_64 ] || { echo "tsan: --gen-expected needs MACHO_RUN_ARCH=x86_64"; exit 2; }
  D=macho-run-tsan-tests/run
  ssh "$MACHOST" "mkdir -p $D" || exit 1
  rsync -a --delete "$OUT/" "$MACHOST:$D/" --exclude '*.rc' --exclude '*.out' --exclude '*.err' --exclude '*.log' --exclude '*.o' || exit 1
  for id in "${built[@]}"; do
    ssh "$MACHOST" "cd $D && env $(envs "$id" | tr '\n' ' ') ./$id > $id.out 2> $id.err < /dev/null; echo \$? > $id.rc"
    for x in rc out err; do scp -q "$MACHOST:$D/$id.$x" "$OUT/$id.$x"; done
    render "$id" > "$A/$id.expected"
    echo "wrote $id.expected (exit $(cat "$OUT/$id.rc"))"
  done
  exit $((fail != 0))
fi
for id in "${built[@]}"; do
  n=$((n+1))
  e=(--env TSAN_SYMBOLIZER_PATH="$SYMBOLIZER")
  for v in $(envs "$id"); do e+=(--env "$v"); done
  for ((i = 1; i <= COUNT; i++)); do
    { "$MACHO_RUN_LOADER" $NATIVE_OPT --clean-env --timeout 120 "${e[@]}" "$OUT/$id" > "$OUT/$id.out" 2> "$OUT/$id.err" < /dev/null
      echo $? > "$OUT/$id.rc"; } 2> /dev/null   # Bash reports the SIGABRT of a run
    render "$id" > "$OUT/$id.actual"
    if ! diff -u "$A/$id.expected" "$OUT/$id.actual" > "$OUT/$id.diff"; then
      echo "FAIL $id: run $i of $COUNT differs from $id.expected"; head -${TSAN_DIFF_LINES:-20} "$OUT/$id.diff"; fail=$((fail+1))
      continue 2
    fi
  done
  [ $VERBOSE = 1 ] && echo "ok   $id (exit $(cat "$OUT/$id.rc"), $COUNT runs)"
done
echo "tsan $MACHO_RUN_ARCH: $n tests, $fail failed"
[ $fail = 0 ]
