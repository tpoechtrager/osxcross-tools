#!/usr/bin/env bash
# AddressSanitizer of the GCC fork (libasan.8.dylib): the programs of tests/asan, built with GCC -fsanitize=address, give
# the same exit status and the same error lines as on macOS 26 (<id>.expected, reduced by normalize.py; they come from
# the x86_64 programs). Run: MACHO_RUN_ARCH=x86_64|arm64 tests/asan-gcc/run.sh [id ...]
# GCC_TARGET is the installation directory of the GCC fork with libasan (default: the target of tests/gcc-blocks-ci in
# the scratch area of the maintainer); without it the script says "skipped" and succeeds.
#   --gen-expected [host]   run the programs on a Mac by ssh (default 192.0.2.12) and write the .expected files. Only
#                           for x86_64.
# Native mode (--native) is the default, MACHO_RUN_NATIVE=0 selects Unicorn.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-x86_64} MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh"
A=$B/tests/asan-gcc; AS=$B/tests/asan
GCC_TARGET=${GCC_TARGET:-$HOME/dev/oc-implementations/tests/gcc-blocks-ci/target}
case $MACHO_RUN_ARCH in
  x86_64) CPU=x86_64;;
  arm64) CPU=aarch64;;
  *) echo "asan-gcc: MACHO_RUN_ARCH must be x86_64 or arm64"; exit 2;;
esac
GCC=$(ls "$GCC_TARGET"/bin/$CPU-apple-darwin*-gcc 2>/dev/null | grep -E 'darwin[0-9.]+-gcc$' | tail -1)
GXX=${GCC%gcc}g++
LIBDIR=$(ls -d "$GCC_TARGET"/$CPU-apple-darwin*/lib 2>/dev/null | tail -1)
MACHO_RUN_LOADER=${MACHO_RUN_LOADER:-macho-run}; case $MACHO_RUN_LOADER in /*) ;; *) MACHO_RUN_LOADER=$B/$MACHO_RUN_LOADER;; esac
OUT=${ASAN_GCC_OUT:-$TMPDIR/asan-gcc-$MACHO_RUN_ARCH}
GEN=; MACHOST=192.0.2.12
if [ "$1" = --gen-expected ]; then GEN=1; shift; case $1 in *.*.*.*) MACHOST=$1; shift;; esac; fi
ONLY=" $* "
[ -x "$GCC" ] && [ -f "$LIBDIR/libasan.8.dylib" ] || { echo "asan-gcc: skipped, no GCC with libasan in GCC_TARGET"; exit 0; }
NATIVE_OPT=--unicorn; [ "${MACHO_RUN_NATIVE:-1}" = 1 ] && NATIVE_OPT=--native
mkdir -p "$OUT"; cp "$LIBDIR"/libasan.8.dylib "$LIBDIR"/libstdc++.6.dylib "$LIBDIR"/libgcc_s.1.1.dylib "$OUT/"
export PATH=$(dirname "$GCC"):$PATH
fail=0; n=0
ids() { awk '!/^#/ && NF && $1 != "sym-off" && $1 != "sym-dladdr" && $2 != "leak-exit.c" {print $1}' "$AS/TESTS"; }
field() { awk -v id="$1" '$1 == id {print}' "$AS/TESTS"; }
envs() { local t; set -- $(field "$1"); shift 2; for t; do case $t in -*) ;; *=*) echo "$t";; esac; done; }
for id in $(ids); do
  [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
  set -- $(field "$id"); src=$2
  case $src in *.cpp) cc=$GXX;; *) cc=$GCC;; esac
  "$cc" -fsanitize=address -g -O0 -fno-omit-frame-pointer "$AS/$src" -o "$OUT/$id" -Wl,-rpath,@executable_path > "$OUT/$id.cc.log" 2>&1 \
    || { echo "FAIL $id: does not build (see $OUT/$id.cc.log)"; fail=$((fail+1)); continue; }
done
render() { echo "exit $(cat "$OUT/$1.rc")"; echo "--- stdout"; cat "$OUT/$1.out"; echo "--- report"; python3 -I "$A/normalize.py" < "$OUT/$1.err"; }
if [ -n "$GEN" ]; then
  [ $MACHO_RUN_ARCH = x86_64 ] || { echo "asan-gcc: --gen-expected needs MACHO_RUN_ARCH=x86_64"; exit 2; }
  D=agents/asan-gcc-tests/run
  ssh "$MACHOST" "mkdir -p $D" || exit 1
  rsync -a --delete "$OUT/" "$MACHOST:$D/" --exclude '*.rc' --exclude '*.out' --exclude '*.err' --exclude '*.log' --exclude '*.actual' --exclude '*.diff' || exit 1
  for id in $(ids); do
    [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
    [ -x "$OUT/$id" ] || continue
    e=(); for v in $(envs "$id"); do e+=("$v"); done
    ssh "$MACHOST" "cd $D && env ${e[*]} ./$id > $id.out 2> $id.err < /dev/null; echo \$? > $id.rc"
    for x in rc out err; do scp -q "$MACHOST:$D/$id.$x" "$OUT/$id.$x"; done
    render "$id" > "$A/$id.expected"; echo "wrote $id.expected"
  done
  ssh "$MACHOST" "rm -rf agents/asan-gcc-tests"
  exit 0
fi
for id in $(ids); do
  [ "$ONLY" != "  " ] && [[ $ONLY != *" $id "* ]] && continue
  [ -x "$OUT/$id" ] || continue
  n=$((n+1))
  e=(); for v in $(envs "$id"); do e+=(--env "$v"); done
  "$MACHO_RUN_LOADER" $NATIVE_OPT --clean-env --timeout 120 "${e[@]}" "$OUT/$id" > "$OUT/$id.out" 2> "$OUT/$id.err" < /dev/null
  echo $? > "$OUT/$id.rc"
  render "$id" > "$OUT/$id.actual"
  if [ ! -f "$A/$id.expected" ]; then echo "FAIL $id: no $id.expected"; fail=$((fail+1))
  elif ! diff -u "$A/$id.expected" "$OUT/$id.actual" > "$OUT/$id.diff"; then
    echo "FAIL $id: report differs from $id.expected"; head -12 "$OUT/$id.diff"; fail=$((fail+1))
  fi
done
echo "asan-gcc $MACHO_RUN_ARCH: $n tests, $fail failed"
[ $fail = 0 ]
