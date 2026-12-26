#!/usr/bin/env bash
# UndefinedBehaviorSanitizer in the emulator: programs built with -fsanitize=undefined (LLVM's runtime dylib next to the
# program) give the reports that the same binary gives on macOS. Run: MACHO_RUN_ARCH=x86_64|arm64 tests/ubsan/run.sh [-v] [id ...]
#
# TESTS lists the programs. The report is reduced by normalize.py (no addresses, only the frames of the program and
# of the runtime) and compared with <id>.expected, together with the exit status and stdout.
#   --gen-expected HOST     build, run on a Mac by ssh (directory ~/macho-run-ubsan-tests) and write
#                           the .expected files. Only for x86_64: the binary of the PC runs on the Mac.
# Native mode (--native) is the default, MACHO_RUN_NATIVE=0 selects Unicorn. ASAN_RT and UBSAN_RT are the runtime dylibs (default: those
# of the LLVM of clang).
# UBSAN_PREBUILT=1 runs the programs that an earlier run built into UBSAN_OUT (copied to a host without SDK and ld64, such
# as a phone). Without the runtime or an SDK the script says "skipped" and succeeds.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-x86_64} MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh"
A=$B/tests/ubsan
[ -d "$TMPDIR/cctools/lib" ] && export LD_LIBRARY_PATH=$TMPDIR/cctools/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}   # libtapi of ld64
MACHO_RUN_LOADER=${MACHO_RUN_LOADER:-macho-run}; case $MACHO_RUN_LOADER in /*) ;; *) MACHO_RUN_LOADER=$B/$MACHO_RUN_LOADER;; esac
OUT=${UBSAN_OUT:-$TMPDIR/ubsan-$MACHO_RUN_ARCH}
MACHOST=; VERBOSE=0
while [ $# -gt 0 ]; do
  case $1 in
    -v) VERBOSE=1; shift;;
    --gen-expected) MACHOST=$2; [ -n "$MACHOST" ] || { echo "ubsan: --gen-expected needs a host"; exit 2; }; shift 2;;
    *) break;;
  esac
done
ONLY=" $* "
RT_ASAN=${ASAN_RT:-$(ls "$CLANG_DIR"/../lib/clang/*/lib/darwin/libclang_rt.asan_osx_dynamic.dylib 2>/dev/null | tail -1)}
RT_UBSAN_MIN=${UBSAN_MIN_RT:-$(ls "$CLANG_DIR"/../lib/clang/*/lib/darwin/libclang_rt.ubsan_minimal_osx_dynamic.dylib 2>/dev/null | tail -1)}
RT_UBSAN=${UBSAN_RT:-$(ls "$CLANG_DIR"/../lib/clang/*/lib/darwin/libclang_rt.ubsan_osx_dynamic.dylib 2>/dev/null | tail -1)}
SYMBOLIZER=$CLANG_DIR/llvm-symbolizer
PRE=${UBSAN_PREBUILT:-0}
[ -x "$SYMBOLIZER" ] || SYMBOLIZER=$(command -v llvm-symbolizer)
[ $PRE = 1 ] || [ -f "$RT_UBSAN" ] || { echo "ubsan: skipped, no libclang_rt.ubsan_osx_dynamic.dylib (UBSAN_RT)"; exit 0; }
[ $PRE = 1 ] || [ -d "$SDK" ] || { echo "ubsan: $MACHO_RUN_ARCH skipped, no SDK"; exit 0; }
[ $PRE = 1 ] || [ -x "$LD" ] || { echo "ubsan: skipped, no ld64"; exit 0; }
NATIVE_OPT=--unicorn; [ "${MACHO_RUN_NATIVE:-1}" = 1 ] && NATIVE_OPT=--native
mkdir -p "$OUT"; [ $PRE = 1 ] || cp "$RT_UBSAN" "$RT_UBSAN_MIN" "$OUT/"; [ -f "$RT_ASAN" ] && cp "$RT_ASAN" "$OUT/"
fail=0; n=0
ids() { awk '!/^#/ && NF {print $1}' "$A/TESTS"; }
field() { awk -v id="$1" '$1 == id {print}' "$A/TESTS"; }   # the line of a test
build() { # id: compile and link (and dsymutil)
  local id=$1 line src cc=() opts=() t san
  line=$(field "$id"); set -- $line; src=$2; shift 2
  for t; do case $t in -*) opts+=("$t");; esac; done
  case " ${opts[*]} " in *" -fsanitize=address,undefined "*) ;; *) opts=("-fsanitize=undefined" "${opts[@]}");; esac
  san=(); for t in "${opts[@]}"; do case $t in -fsanitize*) san+=("$t");; esac; done
  case $src in
    *.cpp) cc=("$CLANG_DIR/clang" --driver-mode=g++ -std=c++17);;
    *) cc=("$CLANG_DIR/clang");;
  esac
  # The object file stays: dsymutil reads the debug information from it (the debug map of the link).
  "${cc[@]}" -target $MACHO_RUN_ARCH-apple-macos13.0 -isysroot "$SDK" -Wno-incompatible-sysroot -O0 -g -fno-omit-frame-pointer \
    "${opts[@]}" -c "$A/$src" -o "$OUT/$id.o" > "$OUT/$id.cc.log" 2>&1 \
    && "${cc[@]}" -target $MACHO_RUN_ARCH-apple-macos13.0 -isysroot "$SDK" -Wno-incompatible-sysroot "${san[@]}" \
    -fuse-ld="$LD" "$OUT/$id.o" -o "$OUT/$id" -Wl,-rpath,@executable_path >> "$OUT/$id.cc.log" 2>&1 || return 1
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
  python3 -I "$B/tests/asan/normalize.py" "$1" < "$OUT/$1.err"
}
for id in $(ids); do
  [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
  [ $PRE = 1 ] && continue
  if ! build "$id"; then echo "FAIL $id: does not build (see $OUT/$id.cc.log)"; fail=$((fail+1)); n=$((n+1)); continue; fi
done
if [ -n "$MACHOST" ]; then
  [ $MACHO_RUN_ARCH = x86_64 ] || { echo "ubsan: --gen-expected needs MACHO_RUN_ARCH=x86_64"; exit 2; }
  D=macho-run-ubsan-tests/run
  ssh "$MACHOST" "mkdir -p $D" || exit 1
  rsync -a --delete "$OUT/" "$MACHOST:$D/" --exclude '*.rc' --exclude '*.out' --exclude '*.err' --exclude '*.log' --exclude '*.o' || exit 1
  for id in $(ids); do
    [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
    [ -x "$OUT/$id" ] || continue
    e=(); for v in $(envs "$id"); do e+=("$v"); done
    ssh "$MACHOST" "cd $D && env ${e[*]} ./$id > $id.out 2> $id.err < /dev/null; echo \$? > $id.rc"
    for x in rc out err; do scp -q "$MACHOST:$D/$id.$x" "$OUT/$id.$x"; done
    # atos cannot attach to the process over ssh: the Mac prints the frames of the program without lines
    python3 -I "$B/tests/asan/symbolize-offline.py" "$OUT/$id" "$SYMBOLIZER" < "$OUT/$id.err" > "$OUT/$id.err2" && mv "$OUT/$id.err2" "$OUT/$id.err"
    render "$id" > "$A/$id.expected"
    echo "wrote $id.expected (exit $(cat "$OUT/$id.rc"))"
  done
  exit 0
fi
for id in $(ids); do
  [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
  [ -x "$OUT/$id" ] || continue
  n=$((n+1))
  e=()
  for v in $(envs "$id"); do e+=(--env "$v"); done
  e+=(--env ASAN_SYMBOLIZER_PATH="$SYMBOLIZER" --env UBSAN_SYMBOLIZER_PATH="$SYMBOLIZER")
  "$MACHO_RUN_LOADER" $NATIVE_OPT --clean-env --timeout 120 "${e[@]}" "$OUT/$id" > "$OUT/$id.out" 2> "$OUT/$id.err" < /dev/null
  echo $? > "$OUT/$id.rc"
  render "$id" > "$OUT/$id.actual"
  xfail=0; case " $(field "$id") " in *" XFAIL "*) xfail=1;; esac
  if [ ! -f "$A/$id.expected" ]; then echo "FAIL $id: no $id.expected"; fail=$((fail+1))
  elif diff -u "$A/$id.expected" "$OUT/$id.actual" > "$OUT/$id.diff"; then
    [ $VERBOSE = 1 ] && echo "ok   $id (exit $(cat "$OUT/$id.rc"))"
    [ $xfail = 1 ] && echo "note $id: passes, remove XFAIL"
  elif [ $xfail = 1 ]; then
    echo "limit $id: report differs from $id.expected (known)"
  else
    echo "FAIL $id: report differs from $id.expected"; head -${UBSAN_DIFF_LINES:-12} "$OUT/$id.diff"; fail=$((fail+1))
  fi
done
echo "ubsan $MACHO_RUN_ARCH: $n tests, $fail failed"
[ $fail = 0 ]
