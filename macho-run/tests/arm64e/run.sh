#!/usr/bin/env bash
# arm64e programs for macOS: pointer authentication, the pointer formats of arm64e and the choice between the slices
# arm64 and arm64e. Run: tests/arm64e/run.sh [-v]
#
# MACHO_RUN_NATIVE=1 runs the programs with --native (without pointer authentication), else they run under Unicorn, with
# checked signatures if the runtime arm64e-macos exists, and with --no-ptrauth. MACHO_RUN_DYNARMIC=1 does the same with
# the experimental dynarmic backend, where the loader has it. ARM64E_REQUIRE_CHECKED=1: a missing
# runtime is a failure. The last line says how many checks ran with checked signatures.
# The programs go into ARM64E_OUT (default tmp/arm64e), which is emptied first: it must be a directory that this script
# has made, or an empty one.
# ARM64E_PREBUILT=1 runs the programs that an earlier run has built into ARM64E_OUT (for a host without SDK and ld64).
# Without a macOS SDK or ld64 the script says "skipped" and succeeds.
export MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos
unset MACHO_RUN_TARGET MACHO_RUN_VERSION_MIN
. "$(dirname "$0")/../../env.sh"
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # of dynarmic, not that of the user
T=$B/tests/arm64e
MACHO_RUN_LOADER=${MACHO_RUN_LOADER:-macho-run}; case $MACHO_RUN_LOADER in /*) ;; *) MACHO_RUN_LOADER=$B/$MACHO_RUN_LOADER;; esac
OUT=${ARM64E_OUT:-$TMPDIR/arm64e}
PRE=${ARM64E_PREBUILT:-0}
VERBOSE=0; [ "$1" = -v ] && VERBOSE=1
if [ $PRE != 1 ]; then
  [ -d "$SDK" ] && grep -qE 'arm64e-macos' "$SDK/usr/lib/libSystem.tbd" 2> /dev/null ||
    { echo "arm64e: skipped, no macOS SDK with arm64e"; exit 0; }
  [ -x "$LD" ] || { echo "arm64e: skipped, no ld64"; exit 0; }
fi
NATIVE=0; [ "${MACHO_RUN_NATIVE:-0}" = 1 ] && NATIVE=1
BASE_OPTS=--clean-env; [ $NATIVE = 1 ] || BASE_OPTS="--unicorn --clean-env"
if [ $NATIVE = 0 ] && [ "${MACHO_RUN_DYNARMIC:-0}" = 1 ]; then
  case $("$MACHO_RUN_LOADER" --dynarmic 2>&1) in *"without dynarmic"*) echo "arm64e: skipped, $MACHO_RUN_LOADER has no dynarmic"; exit 0;; esac
  BASE_OPTS="--dynarmic --clean-env"
fi
fail=0; n=0
bad() { echo "FAIL arm64e $*"; fail=$((fail+1)); }
NOTE='^macho-run: pointer authentication is not performed for this arm64e program'

# cc <arch> <minimum version> <arguments>...
cc() {
  local a=$1 v=$2; shift 2
  "$CLANG_DIR/clang" -target "$a-apple-macos$v" -isysroot "$SDK" -Wno-incompatible-sysroot -O1 -fblocks -fuse-ld="$LD" "$@" \
    >> "$OUT/build.log" 2>&1
}
# The directories: opcodes of LC_DYLD_INFO with BIND_OPCODE_THREADED (macOS 11), chained fixups with 24-bit ordinals
# (format 12, macOS 12), the same with 16-bit ordinals (format 1), and format 9, for which a linker of that time is
# missing: its slots are those of format 12 as long as an ordinal needs no more than 16 bits.
build_dir() { # name, minimum version, linker options
  local D=$OUT/$1 v=$2; shift 2
  mkdir -p "$D"
  cc arm64e $v -dynamiclib -DDEP -install_name @loader_path/dep.dylib "$T/dl-plugin.c" "$@" -o "$D/dep.dylib"
  cc arm64e $v -dynamiclib -install_name @loader_path/plugin.dylib "$T/dl-plugin.c" "$D/dep.dylib" -Wl,-U,_host_value "$@" -o "$D/plugin.dylib"
  cc arm64e $v "$T/dl.c" "$D/dep.dylib" "$@" -o "$D/dl"
  cc arm64e $v "$T/calls.c" -Wl,-U,_not_there "$@" -o "$D/calls"
  cc arm64e $v --driver-mode=g++ -std=c++17 "$T/cxx.cpp" "$@" -o "$D/cxx"
  cc arm64e $v -dynamiclib -DFIRST -install_name @loader_path/reload-first.dylib "$T/reload.c" "$D/dep.dylib" "$@" \
    -o "$D/reload-first.dylib"
  python3 -I "$T/image.py" ordinal "$D/reload-first.dylib" || bad "$D: no bind to damage"
  cc arm64e $v -dynamiclib -DSECOND -install_name @loader_path/reload-second.dylib "$T/reload.c" "$@" -o "$D/reload-second.dylib"
  cc arm64e $v "$T/reload.c" "$D/dep.dylib" "$@" -o "$D/reload"
  cc arm64e $v -dynamiclib -DLIB -install_name @loader_path/values.dylib "$T/addend.c" "$@" -o "$D/values.dylib"
  cc arm64e $v -fno-stack-protector "$T/addend.c" "$D/values.dylib" -Wl,-U,_missing "$@" -o "$D/addend"
  cp "$D/dl" "$D/leave" && python3 -I "$T/image.py" leave "$D/leave" || bad "$D: no chain to damage"
  for p in threads signals state spawn fault; do cc arm64e $v "$T/$p.c" "$@" -o "$D/$p"; done
  cc arm64e $v --driver-mode=g++ "$T/fault-vtable.cpp" "$@" -o "$D/fault-vtable"
}
DIRS="opcodes:opcodes chained24:12 chained16:1 chained9:9"
if [ $PRE != 1 ]; then
  MARK=$OUT/.macho-run-arm64e-tests
  if [ -e "$OUT" ] && [ ! -f "$MARK" ] && [ -n "$(ls -A "$OUT" 2>&1)" ]; then
    echo "arm64e: $OUT exists and is not a directory of this script (ARM64E_OUT)" >&2; exit 2
  fi
  [ ! -f "$MARK" ] || rm -rf "${OUT:?}"
  mkdir -p "$OUT" && : > "$MARK" && : > "$OUT/build.log" || exit 2
  build_dir opcodes 11.0 -Wl,-no_fixup_chains
  build_dir chained24 12.0
  build_dir chained16 11.0 -Wl,-fixup_chains
  cp -r "$OUT/chained24" "$OUT/chained9"
  for f in "$OUT"/chained9/*; do [ -z "$(python3 -I "$T/image.py" kinds "$f")" ] || python3 -I "$T/image.py" format "$f" 12 9; done
  for d in $DIRS; do
    n=$((n+1)); got=$(python3 -I "$T/image.py" kinds "$OUT/${d%:*}/calls")
    [ "$got" = "${d#*:}" ] || bad "${d%:*}: the linker made the format '$got'"
  done
  # A chain that goes on in the next page.
  cc arm64e 12.0 "$T/pages.c" -o "$OUT/chained24/pages"
  cp "$OUT/chained24/pages" "$OUT/chained24/damaged-pages"
  python3 -I "$T/image.py" page "$OUT/chained24/damaged-pages" || bad "page: nothing to damage"
  # Damaged opcodes, and binds with an inline addend, which ld64 does not make.
  for f in table opcode addend; do
    cp "$OUT/opcodes/addend" "$OUT/opcodes/damaged-$f"
    python3 -I "$T/image.py" $f "$OUT/opcodes/damaged-$f" || bad "$f: nothing to damage"
  done
  # Initializers and terminators in tables, which newer deployment targets replace by __init_offsets.
  cc arm64e 11.0 "$T/tables.c" -Wl,-no_fixup_chains -o "$OUT/opcodes/tables"
  cc arm64e 11.0 -dynamiclib -DPLUGIN -install_name @loader_path/tables.dylib "$T/tables.c" \
    -Wl,-no_fixup_chains -o "$OUT/opcodes/tables.dylib"
  # An arm64 dylib in an arm64e program, at launch and with dlopen.
  mkdir -p "$OUT/mixed" "$OUT/mixed-dlopen" "$OUT/fat"
  cp "$OUT/chained24/dl" "$OUT/chained24/plugin.dylib" "$OUT/mixed/"
  cc arm64 12.0 -dynamiclib -DDEP -install_name @loader_path/dep.dylib "$T/dl-plugin.c" -o "$OUT/mixed/dep.dylib"
  cp "$OUT/chained24/dl" "$OUT/chained24/dep.dylib" "$OUT/mixed-dlopen/"
  cc arm64 12.0 -dynamiclib -install_name @loader_path/plugin.dylib "$T/dl-plugin.c" "$OUT/mixed/dep.dylib" -Wl,-U,_host_value \
    -o "$OUT/mixed-dlopen/plugin.dylib"
  # The program links the arm64e build of the dylib, which the arm64 one then replaces.
  for a in arm64e arm64; do
    cc $a 12.0 --driver-mode=g++ -std=c++17 -dynamiclib -install_name @loader_path/mixed.dylib "$T/mixed-lib.mm" -lobjc \
      -o "$OUT/mixed/mixed.dylib"
    [ $a = arm64 ] || cc $a 12.0 --driver-mode=g++ -std=c++17 "$T/mixed-main.mm" "$OUT/mixed/mixed.dylib" -lobjc -o "$OUT/mixed/mixed"
  done
  # The other direction: an arm64 program with an arm64e dylib at launch, and with a plugin that has no arm64 slice.
  mkdir -p "$OUT/reverse" "$OUT/reverse-dlopen"
  cc arm64 12.0 "$T/dl.c" "$OUT/mixed/dep.dylib" -o "$OUT/reverse/dl"
  cp "$OUT/chained24/dep.dylib" "$OUT/chained24/plugin.dylib" "$OUT/reverse/"
  cp "$OUT/reverse/dl" "$OUT/mixed/dep.dylib" "$OUT/reverse-dlopen/"
  cc x86_64 12.0 -dynamiclib -DDEP "$T/dl-plugin.c" -install_name @loader_path/plugin.dylib -o "$OUT/reverse-dlopen/x86_64.dylib"
  "$LIPO" -create "$OUT/chained24/plugin.dylib" "$OUT/reverse-dlopen/x86_64.dylib" -output "$OUT/reverse-dlopen/plugin.dylib" \
    >> "$OUT/build.log" 2>&1
  # Static programs, damaged ones too. They link the C library of the runtime arm64e-macos.
  if [ -f "$B/build/macho-runtime/arm64e-macos/libc.a" ]; then
    mkdir -p "$OUT/static"
    MACHO_RUN_ARCH=arm64e "$B/tests/clang-ref" -O1 -c "$T/static.c" -o "$OUT/static/ok.o" >> "$OUT/build.log" 2>&1
    MACHO_RUN_ARCH=arm64e "$B/tests/link-static" -o "$OUT/static/ok" "$OUT/static/ok.o" >> "$OUT/build.log" 2>&1
    for f in flags size start overlap; do
      cp "$OUT/static/ok" "$OUT/static/$f"; python3 -I "$T/image.py" static-$f "$OUT/static/$f" || bad "static-$f: nothing to damage"
    done
  fi
  # Universal files: the exit code names the slice.
  for a in arm64 arm64e; do
    echo "int main(void) { return $([ $a = arm64 ] && echo 64 || echo 65); }" > "$OUT/fat/$a.c"
    cc $a 12.0 "$OUT/fat/$a.c" -o "$OUT/fat/$a"
  done
  "$LIPO" -create "$OUT/fat/arm64" "$OUT/fat/arm64e" -output "$OUT/fat/both" >> "$OUT/build.log" 2>&1
  "$LIPO" -create "$OUT/chained24/dep.dylib" "$OUT/mixed/dep.dylib" -output "$OUT/fat/dep.dylib" >> "$OUT/build.log" 2>&1
  cp "$OUT/chained24/dl" "$OUT/chained24/plugin.dylib" "$OUT/fat/"
fi

# run <name> <expected exit code> <program and arguments>...: OPTS are the options of the loader. The output goes to
# $OUT/out and $OUT/err.
run() {
  local name=$1 want=$2 rc; shift 2
  n=$((n+1))
  "$MACHO_RUN_LOADER" $BASE_OPTS --timeout 120 $OPTS "$@" > "$OUT/out" 2> "$OUT/err"; rc=$?
  if [ $rc != "$want" ]; then
    bad "$name: exit $rc, expected $want: $(tail -1 "$OUT/out") $(tail -1 "$OUT/err")"; return 1
  fi
  [ $VERBOSE = 1 ] && echo "ok   arm64e $name: $(tail -1 "$OUT/err")"
  return 0
}
notes() { # name, expected number of lines that say that signatures are not checked
  local k; k=$(grep -c "$NOTE" "$OUT/err")
  [ "$k" = "$2" ] || bad "$1: $k notes, expected $2"
  # Nothing else on stderr.
  [ "$(grep -vc "$NOTE" "$OUT/err")" = 0 ] || bad "$1: $(grep -v "$NOTE" "$OUT/err" | head -1)"
}
programs() { # mode, notes
  local d f mode=$1 k=$2
  for d in $DIRS; do
    d=${d%:*}
    for f in calls cxx threads signals state dl reload; do
      run "$mode $d/$f" 0 "$OUT/$d/$f" && notes "$mode $d/$f" $k
      grep -q '^done$' "$OUT/out" || bad "$mode $d/$f: the program did not finish"
    done
    run "$mode $d/addend" 0 "$OUT/$d/addend" && notes "$mode $d/addend" $k
    refused "$mode $d/leave" 'leaves its page|outside the segment|outside segment' "$OUT/$d/leave"
    run "$mode $d/spawn" 4 "$OUT/$d/spawn" && notes "$mode $d/spawn" $k
    [ "$(tr '\n' ' ' < "$OUT/out")" = 'child fork 42 last ' ] || bad "$mode $d/spawn: output $(tr '\n' ' ' < "$OUT/out")"
  done
}
refused() { # name, message, program: a damaged image
  run "$1" 118 "$3" && { grep -qE "$2" "$OUT/err" || bad "$1: message $(tail -1 "$OUT/err")"; }
}
damaged() { # mode
  local f
  run "$1 pages" 0 "$OUT/chained24/pages"
  refused "$1 pages" 'a chain of fixups leaves its page' "$OUT/chained24/damaged-pages"
  run "$1 inline addend" 0 "$OUT/opcodes/damaged-addend" -8
  refused "$1 threaded table" 'does not fit the table of [0-9]+ threaded binds' "$OUT/opcodes/damaged-table"
  refused "$1 threaded opcode" 'bind opcode 0xa0 does not fit the table' "$OUT/opcodes/damaged-opcode"
  run "$1 tables" 0 "$OUT/opcodes/tables"
  [ "$(tr '\n' ' ' < "$OUT/out")" = 'init 1 init 2 term ' ] || bad "$1 tables: output $(tr '\n' ' ' < "$OUT/out")"
  [ -f "$OUT/static/ok" ] || return 0
  run "$1 static" 0 "$OUT/static/ok"
  refused "$1 static flags" '__thread_starts: unknown flags' "$OUT/static/flags"
  refused "$1 static size" '__thread_starts: section of size' "$OUT/static/size"
  refused "$1 static start" '__thread_starts: a chain leaves the segments' "$OUT/static/start"
  refused "$1 static overlap" '__thread_starts: overlapping chains' "$OUT/static/overlap"
}
# Slices. The arm64 one is the default.
slices() { # mode, notes for an arm64e slice
  run "$1 fat" 64 "$OUT/fat/both" && notes "$1 fat" 0
  run "$1 fat --arch arm64" 64 --arch arm64 "$OUT/fat/both"
  run "$1 fat --arch arm64e" 65 --arch arm64e "$OUT/fat/both" && notes "$1 fat --arch arm64e" $2
  run "$1 arm64e --arch arm64" 118 --arch arm64 "$OUT/fat/arm64e"
  run "$1 fat dylib" 0 "$OUT/fat/dl" && notes "$1 fat dylib" $2
}
if [ $NATIVE = 1 ]; then OPTS=--native; else OPTS=--no-ptrauth; fi
programs "$OPTS" 1
slices "$OPTS" 1
run "$OPTS mixed" 0 "$OUT/mixed/dl" && notes "$OPTS mixed" 1
run "$OPTS mixed Objective-C, C++, blocks" 0 "$OUT/mixed/mixed" && notes "$OPTS mixed Objective-C, C++, blocks" 1
damaged "$OPTS"
# An arm64 program with an arm64e dylib. Natively the keys can only be switched off at launch.
run "$OPTS reverse" 0 "$OUT/reverse/dl" && notes "$OPTS reverse" 0
if [ $NATIVE = 1 ]; then
  run "$OPTS reverse-dlopen" 0 "$OUT/reverse-dlopen/dl" refused
  grep -q 'an arm64e dylib in a running arm64 program' "$OUT/out" || bad "$OPTS reverse-dlopen: $(tail -1 "$OUT/out")"
else
  run "$OPTS reverse-dlopen" 0 "$OUT/reverse-dlopen/dl"
  [ "${MACHO_RUN_DYNARMIC:-0}" = 1 ] || run "reverse --cpu a72" 118 --cpu a72 "$OUT/reverse/dl"
  [ "${MACHO_RUN_DYNARMIC:-0}" = 1 ] || run "reverse-dlopen --cpu a72" 0 --cpu a72 "$OUT/reverse-dlopen/dl" refused
fi
run "$OPTS mixed-dlopen" 0 "$OUT/mixed-dlopen/dl" && notes "$OPTS mixed-dlopen" 1
for m in discriminator key data-key data; do run "$OPTS fault $m" 0 "$OUT/chained24/fault" $m; done
fault() { # name, exit code, pattern of the message, handler output, program and arguments
  local name=$1 want=$2 msg=$3 sig=$4; shift 4
  run "$name" "$want" "$@" && { grep -qE "$msg" "$OUT/err" || bad "$name: message $(tail -1 "$OUT/err")"; }
  [ -n "$sig" ] || return 0
  run "$name, handler" 42 "$@" handler
  [ "$(cat "$OUT/out")" = "$sig" ] || bad "$name, handler: $(cat "$OUT/out"), expected $sig"
}
unchecked=$n
if [ $NATIVE = 1 ]; then
  echo "arm64e: checked signatures: not with --native"
elif [ ! -f "$B/build/macho-runtime/arm64e-macos/libsystem" ]; then
  echo "arm64e: checked signatures: not run, no runtime arm64e-macos (make rt)"
  [ "${ARM64E_REQUIRE_CHECKED:-0}" = 1 ] && bad "no runtime arm64e-macos"
else
  OPTS=
  programs checked 0
  slices checked 0
  damaged checked
  fault "initializer" 114 'pointer authentication failed: wrong signature \(key IA\)' "" --env BREAK=init "$OUT/opcodes/tables"
  [ "$(cat "$OUT/out")" = 'init 1' ] || bad "initializer: output $(tr '\n' ' ' < "$OUT/out")"
  fault "terminator" 114 'pointer authentication failed: wrong signature \(key IA\)' "" --env BREAK=term "$OUT/opcodes/tables"
  grep -q term "$OUT/out" && bad "terminator: it ran"
  # An arm64 dylib of the launch turns the checks off for the whole program; later it is refused.
  run "mixed" 0 "$OUT/mixed/dl" && notes "mixed" 1
  run "mixed Objective-C, C++, blocks" 0 "$OUT/mixed/mixed" && notes "mixed Objective-C, C++, blocks" 1
  run "mixed-dlopen" 0 "$OUT/mixed-dlopen/dl" refused && notes "mixed-dlopen" 0
  grep -q 'an arm64 dylib in an arm64e program' "$OUT/out" || bad "mixed-dlopen: $(tail -1 "$OUT/out")"
  W='pointer authentication failed: wrong signature'
  for d in opcodes chained24; do
    F=$OUT/$d/fault
    fault "$d unsigned" 114 "$W \(key IA\)" SIGSEGV "$F" unsigned
    fault "$d discriminator" 114 "$W \(key IA\)" SIGSEGV "$F" discriminator
    fault "$d key" 114 "$W \(key IA\)" SIGSEGV "$F" key
    fault "$d data-key" 114 "$W \(key IA\)" SIGSEGV "$F" data-key
    fault "$d return" 114 "$W \(key IB\)" SIGSEGV "$F" return
    fault "$d not-authenticated" 114 'signed pointer used without authentication' SIGSEGV "$F" not-authenticated
    fault "$d data" 112 "$W \(key DA\)" SIGSEGV "$F" data
    fault "$d trap" 121 "$W \(key IA\), breakpoint" SIGTRAP "$F" trap
    fault "$d longjmp" 114 "$W \(key IB\)" SIGSEGV "$F" longjmp
    fault "$d vtable" 121 "$W \(key DA\), breakpoint" "" "$OUT/$d/fault-vtable"
  done
fi
echo "arm64e: $n checks, $((n-unchecked)) of them with checked signatures, $fail failed"
[ $fail = 0 ]
