#!/usr/bin/env bash
# AddressSanitizer in the emulator: programs built with -fsanitize=address (LLVM's runtime dylib next to the program)
# give the reports that the same binary gives on macOS. Run: MACHO_RUN_ARCH=x86_64|arm64 tests/asan/run.sh [-v] [id ...]
#
# TESTS lists the programs. The report is reduced by normalize.py (no addresses, only the frames of the program and
# of the runtime) and compared with <id>.expected, together with the exit status and stdout.
#   --gen-expected HOST     build, run on a Mac by ssh (directory ~/macho-run-asan-tests) and write
#                           the .expected files. Only for x86_64: the binary of the PC runs on the Mac.
# Native mode (--native) is the default, MACHO_RUN_NATIVE=0 selects Unicorn. ASAN_RT is the runtime dylib (default: that of
# the LLVM of clang), ASAN_EXTRA_OPTIONS is appended to ASAN_OPTIONS of every run in the emulator.
# ASAN_PLATFORM=ios builds arm64 programs for iOS (the runtime libclang_rt.asan_ios_dynamic.dylib); ASAN_CFLAGS is
# added to the compiler options (Xcode's runtime with a newer clang: -mllvm -asan-guard-against-version-mismatch=0).
# Tests with -fsanitize=leak use LeakSanitizer alone (LSAN_RT, default: that of the LLVM of clang). They are for macOS.
# ASAN_PREBUILT=1 runs the programs that an earlier run built into ASAN_OUT (copied to a host without SDK and ld64, such
# as a phone). Without the runtime or an SDK the script says "skipped" and succeeds.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-x86_64} MACHO_RUN_PLATFORM=${ASAN_PLATFORM:-macos}
. "$(dirname "$0")/../../env.sh"
A=$B/tests/asan
[ -d "$TMPDIR/cctools/lib" ] && export LD_LIBRARY_PATH=$TMPDIR/cctools/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}   # libtapi of ld64
MACHO_RUN_LOADER=${MACHO_RUN_LOADER:-macho-run}; case $MACHO_RUN_LOADER in /*) ;; *) MACHO_RUN_LOADER=$B/$MACHO_RUN_LOADER;; esac
OUT=${ASAN_OUT:-$TMPDIR/asan-$MACHO_RUN_ARCH}
MACHOST=; VERBOSE=0
while [ $# -gt 0 ]; do
  case $1 in
    -v) VERBOSE=1; shift;;
    --gen-expected) MACHOST=$2; [ -n "$MACHOST" ] || { echo "asan: --gen-expected needs a host"; exit 2; }; shift 2;;
    *) break;;
  esac
done
ONLY=" $* "
case $MACHO_RUN_PLATFORM in
  macos) TARGET=$MACHO_RUN_ARCH-apple-macos13.0 RT_NAME=osx;;
  ios) TARGET=arm64-apple-ios15.0 RT_NAME=ios;;
  *) echo "asan: ASAN_PLATFORM must be macos or ios"; exit 2;;
esac
RT_ASAN=${ASAN_RT:-$(ls "$CLANG_DIR"/../lib/clang/*/lib/darwin/libclang_rt.asan_${RT_NAME}_dynamic.dylib 2>/dev/null | tail -1)}
RT_LSAN=${LSAN_RT:-$(ls "$CLANG_DIR"/../lib/clang/*/lib/darwin/libclang_rt.lsan_${RT_NAME}_dynamic.dylib 2>/dev/null | tail -1)}
SYMBOLIZER=$CLANG_DIR/llvm-symbolizer
PRE=${ASAN_PREBUILT:-0}
[ -x "$SYMBOLIZER" ] || SYMBOLIZER=$(command -v llvm-symbolizer)
[ $PRE = 1 ] || [ -f "$RT_ASAN" ] || { echo "asan: skipped, no libclang_rt.asan_${RT_NAME}_dynamic.dylib (ASAN_RT)"; exit 0; }
[ $PRE = 1 ] || [ -d "$SDK" ] || { echo "asan: $MACHO_RUN_ARCH skipped, no SDK"; exit 0; }
[ $PRE = 1 ] || [ -x "$LD" ] || { echo "asan: skipped, no ld64"; exit 0; }
NATIVE_OPT=--unicorn; [ "${MACHO_RUN_NATIVE:-1}" = 1 ] && NATIVE_OPT=--native
# A runtime from outside the resource directory of clang (Xcode's) is linked by its path.
link=(-fsanitize=address)
case $RT_ASAN in "$CLANG_DIR"/../lib/clang/*) ;; ?*) link=("$OUT/${RT_ASAN##*/}");; esac
mkdir -p "$OUT"; [ $PRE = 1 ] || cp "$RT_ASAN" "$OUT/"
[ $PRE = 1 ] || [ ! -f "$RT_LSAN" ] || cp "$RT_LSAN" "$OUT/"
fail=0; n=0
ids() { # without LeakSanitizer's runtime, not the tests of -fsanitize=leak
  awk -v lsan=$([ -f "$RT_LSAN" ] || [ $PRE = 1 ] && [ $MACHO_RUN_PLATFORM = macos ] && echo 1 || echo 0) \
    '!/^#/ && NF && (lsan || !/ -fsanitize=leak( |$)/) {print $1}' "$A/TESTS"
}
field() { awk -v id="$1" '$1 == id {print}' "$A/TESTS"; }   # the line of a test
build() { # id: compile and link (and dsymutil)
  local id=$1 line src cc=() opts=() t san=-fsanitize=address lib=("${link[@]}")
  line=$(field "$id"); set -- $line; src=$2; shift 2
  for t; do case $t in -*) opts+=("$t");; esac; done
  case $src in
    *.cpp) cc=("$CLANG_DIR/clang" --driver-mode=g++ -std=c++17);;
    *) cc=("$CLANG_DIR/clang");;
  esac
  case " ${opts[*]} " in *" -fsanitize=leak "*) san=; lib=(-fsanitize=leak);; esac
  # The object file stays: dsymutil reads the debug information from it (the debug map of the link).
  "${cc[@]}" -target $TARGET -isysroot "$SDK" -Wno-incompatible-sysroot -O0 -g -fno-omit-frame-pointer \
    $san $ASAN_CFLAGS "${opts[@]}" -c "$A/$src" -o "$OUT/$id.o" > "$OUT/$id.cc.log" 2>&1 \
    && "${cc[@]}" -target $TARGET -isysroot "$SDK" -Wno-incompatible-sysroot "${lib[@]}" \
    -fuse-ld="$LD" "$OUT/$id.o" -o "$OUT/$id" -Wl,-rpath,@executable_path >> "$OUT/$id.cc.log" 2>&1 || return 1
  "$CLANG_DIR/dsymutil" "$OUT/$id" -o "$OUT/$id.dSYM" >> "$OUT/$id.cc.log" 2>&1
}
envs() { # id: the VAR=value words of the test
  local t; set -- $(field "$1"); shift 2
  for t; do case $t in *=*) echo "$t";; esac; done
}
render() { # id: the exit status, stdout and the normalized report of a run in $OUT/$id.{rc,out,err}
  echo "exit $(cat "$OUT/$1.rc")"
  echo "--- stdout"
  cat "$OUT/$1.out"
  echo "--- stderr"
  python3 -I "$A/normalize.py" "$1" < "$OUT/$1.err"
}
for id in $(ids); do
  [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
  [ $PRE = 1 ] && continue
  if ! build "$id"; then echo "FAIL $id: does not build (see $OUT/$id.cc.log)"; fail=$((fail+1)); n=$((n+1)); continue; fi
done
if [ -n "$MACHOST" ]; then
  [ $MACHO_RUN_ARCH = x86_64 ] || { echo "asan: --gen-expected needs MACHO_RUN_ARCH=x86_64"; exit 2; }
  D=macho-run-asan-tests/run
  ssh "$MACHOST" "mkdir -p $D" || exit 1
  rsync -a --delete "$OUT/" "$MACHOST:$D/" --exclude '*.rc' --exclude '*.out' --exclude '*.err' --exclude '*.log' --exclude '*.o' || exit 1
  for id in $(ids); do
    [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
    [ -x "$OUT/$id" ] || continue
    e=(); for v in $(envs "$id"); do e+=("$v"); done
    ssh "$MACHOST" "cd $D && env ${e[*]} ./$id > $id.out 2> $id.err < /dev/null; echo \$? > $id.rc"
    for x in rc out err; do scp -q "$MACHOST:$D/$id.$x" "$OUT/$id.$x"; done
    # atos cannot attach to the process over ssh: the Mac prints the frames of the program without lines
    case " ${e[*]} " in *ASAN_SYMBOLIZER_PATH*|*symbolize=0*) ;; *)
      python3 -I "$A/symbolize-offline.py" "$OUT/$id" "$SYMBOLIZER" < "$OUT/$id.err" > "$OUT/$id.err2" && mv "$OUT/$id.err2" "$OUT/$id.err";; esac
    render "$id" > "$A/$id.expected"
    echo "wrote $id.expected (exit $(cat "$OUT/$id.rc"))"
  done
  exit 0
fi
for id in $(ids); do
  [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
  [ -x "$OUT/$id" ] || continue
  n=$((n+1))
  e=(); sym=1
  for v in $(envs "$id"); do case $v in ASAN_SYMBOLIZER_PATH=*) sym=0;; esac; e+=(--env "$v"); done
  [ $sym = 1 ] && e+=(--env ASAN_SYMBOLIZER_PATH="$SYMBOLIZER" --env LSAN_SYMBOLIZER_PATH="$SYMBOLIZER")
  if [ -n "$ASAN_EXTRA_OPTIONS" ]; then
    o=; for v in $(envs "$id"); do case $v in ASAN_OPTIONS=*) o=${v#ASAN_OPTIONS=}:;; esac; done
    e+=(--env "ASAN_OPTIONS=$o$ASAN_EXTRA_OPTIONS")
  fi
  "$MACHO_RUN_LOADER" $NATIVE_OPT --clean-env --timeout 120 "${e[@]}" "$OUT/$id" > "$OUT/$id.out" 2> "$OUT/$id.err" < /dev/null
  echo $? > "$OUT/$id.rc"
  render "$id" > "$OUT/$id.actual"
  xfail=0; case " $(field "$id") " in *" XFAIL "*) xfail=1;; esac
  if [ ! -f "$A/$id.expected" ]; then echo "FAIL $id: no $id.expected"; fail=$((fail+1))
  elif sed "s/asan_osx_dynamic/asan_${RT_NAME}_dynamic/" "$A/$id.expected" | diff -u - "$OUT/$id.actual" > "$OUT/$id.diff"; then
    [ $VERBOSE = 1 ] && echo "ok   $id (exit $(cat "$OUT/$id.rc"))"
    [ $xfail = 1 ] && echo "note $id: passes, remove XFAIL"
  elif [ $xfail = 1 ]; then
    echo "limit $id: report differs from $id.expected (known)"
  else
    echo "FAIL $id: report differs from $id.expected"; head -${ASAN_DIFF_LINES:-12} "$OUT/$id.diff"; fail=$((fail+1))
  fi
done
echo "asan $MACHO_RUN_ARCH: $n tests, $fail failed"
[ $fail = 0 ]
