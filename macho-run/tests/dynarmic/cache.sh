#!/usr/bin/env bash
# The translations that dynarmic keeps on disk: a program gives the same output with and without them, and a file that
# does not fit is not used. Run: tests/dynarmic/cache.sh [-v]. Needs a loader with dynarmic (make DYNARMIC=1) and the
# runtime arm64-macos. MACHO_RUN_LOADER is another loader to test.
export MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos
. "$(dirname "$0")/../../env.sh" || exit
R=${MACHO_RUN_LOADER:-macho-run}; case $R in /*) ;; *) R=$B/$R;; esac
VERBOSE=0; [ "$1" = -v ] && VERBOSE=1
case $("$R" --dynarmic 2>&1) in *"without dynarmic"*) echo "cache: skipped, $R has no dynarmic"; exit 0;; esac
why=$("$B/tests/have-runtime.sh" arm64:macos) || { echo "cache: skipped, $why"; exit 0; }
unset MACHO_RUN_CODE_CACHE MACHO_RUN_CODE_CACHE_SIZE XDG_CACHE_HOME
OUT=$(mktemp -d "$TMPDIR/dynarmic-cache.XXXXXX") || exit 1
trap 'chmod -R u+rwX "${OUT:?}"; rm -rf "${OUT:?}"' EXIT
D=$OUT/dir; mkdir -m 700 "$D"
export MACHO_RUN_CODE_CACHE_DIR=$D MACHO_RUN_CODE_CACHE_STATS=1
empty() { rm -f "${D:?}"/*-*; }

build() { # output, options...
  local o=$1; shift
  "$B/tests/clang-ref" -O1 -fuse-ld="$LD" "$@" -o "$OUT/$o" 2> "$OUT/$o.log" || { cat "$OUT/$o.log"; echo "cache: cannot build $o"; exit 1; }
}
S=$B/tests/dynarmic/cache.c
build plugin.dylib -DPLUGIN=1 -dynamiclib -install_name @loader_path/plugin.dylib "$S"
build plugin2.dylib -DPLUGIN=2 -dynamiclib -install_name @loader_path/plugin.dylib "$S"
build program -Wl,-segprot,__PATCH,rx,rx "$S"
build changed -Wl,-segprot,__PATCH,rx,rx -DCHANGED "$S"

n=0; fail=0
bad() { echo "FAIL $1: $(tail -n 3 "$OUT/err")"; fail=$((fail+1)); }
# check <name> <pattern of the line about the translations> <arguments>...: the output is that of a run without them.
check() {
  local name=$1 want=$2; shift 2
  n=$((n+1))
  "$R" --dynarmic --clean-env --timeout 60 "$OUT/program" "$@" > "$OUT/out" 2> "$OUT/err" || { bad "$name: exit $?"; return; }
  MACHO_RUN_CODE_CACHE=0 "$R" --dynarmic --clean-env --timeout 60 "$OUT/program" "$@" > "$OUT/plain" 2> /dev/null
  cmp -s "$OUT/out" "$OUT/plain" || { bad "$name: other output"; return; }
  grep -qE "^macho-run: translations: $want$" "$OUT/err" || { bad "$name: expected $want"; return; }
  [ $VERBOSE = 0 ] || echo "ok   $name: $(cat "$OUT/err")"
}
files() { find "$D" -type f -name '*-*' | wc -l; }
SOME='[1-9][0-9]*' FEW='[0-9]{1,2}'
NOTHING="0 in the file, 0 usable, $SOME new" ANY="$SOME in the file, $SOME usable, [0-9]+ new, (not )?written"

check "first start" "$NOTHING, written" work
[ "$(files)" = 1 ] || bad "one file"
check "second start" "($SOME) in the file, \1 usable, $FEW new, not written" work
check "another part of the program" "$SOME in the file, $SOME usable, $SOME new, written" other
check "both parts" "$SOME in the file, $SOME usable, $FEW new, not written" work other

# Only the owner can use the directory and the file.
n=$((n+1))
[ "$(stat -c %a "$D"/*-* "$D/lock" | sort -u)" = 600 ] || bad "mode of the file"
MACHO_RUN_CODE_CACHE_DIR=$OUT/new/a/b check "new directory" "$NOTHING, written" work
n=$((n+1))
[ "$(stat -c %a "$OUT/new" "$OUT/new/a/b" | sort -u)" = 700 ] || bad "mode of the directory"

# Another program or another setting.
mv "$OUT/program" "$OUT/original"; cp "$OUT/changed" "$OUT/program"
check "changed program" "$NOTHING, written" work
cp "$OUT/original" "$OUT/program"
check "the old program again" "($SOME) in the file, \1 usable, $FEW new, not written" work
MACHO_RUN_TEST_CODE_SIZE=64 check "other setting" "$NOTHING, written" work

# A dylib that the program loads, then another one with the same name at the same address.
check "plugin" "$SOME in the file, $SOME usable, $SOME new, written" plugin
check "plugin again" "$SOME in the file, $SOME usable, $FEW new, not written" plugin
mv "$OUT/plugin2.dylib" "$OUT/plugin.dylib"
check "another plugin" "$SOME in the file, $SOME usable, $SOME new, written" plugin
check "another plugin again" "$SOME in the file, $SOME usable, $FEW new, not written" plugin
check "code at the address of the plugin" "$ANY" jit
check "the plugin after that" "$ANY" plugin

# Code that the program makes or changes.
check "new code" "$ANY" jit
check "patched text" "$ANY" patch
[ "$(cat "$OUT/out")" = "patch: 333300" ] || bad "patched text: $(cat "$OUT/out")"
check "patched text again" "$ANY" patch
check "not patched after that" "$ANY" work other

# Processes.
check "fork" "$ANY" fork
n=$((n+1)) # the new program gets the settings of the first one
"$R" --dynarmic --clean-env --env MACHO_RUN_CODE_CACHE_STATS=1 "$OUT/program" exec > "$OUT/out" 2> "$OUT/err"
[ "$(grep -c "translations:" "$OUT/err")" = 2 ] || bad "exec: the new program has no cache"

# Files that are damaged somewhere, or cut off.
damaged() { # name
  check "$1" "$NOTHING, written" work other plugin
  check "after: $1" "$SOME in the file, $SOME usable, $FEW new, not written" work other plugin
}
empty
damaged "no file"
file=$(ls "$D"/*-*); size=$(stat -c %s "$file"); cp "$file" "$OUT/good"
for at in 0 9 25 33 50 4096 4120 4300 $((size / 3)) $((size / 2)) $((size - 1)); do
  python3 - "$OUT/good" "$file" "$at" <<'PY'
import sys
data = bytearray(open(sys.argv[1], "rb").read())
data[int(sys.argv[3])] ^= 0x41
open(sys.argv[2], "wb").write(data)
PY
  damaged "damaged at $at"
done
for k in 0 10 4096 5000 $((size / 2)) $((size - 1)); do
  head -c "$k" "$OUT/good" > "$file"
  damaged "cut off after $k"
done

# What the loader must not trust.
cp "$OUT/good" "$file"; chmod 620 "$file"
check "file that others can write" "$NOTHING, written" work other plugin
empty; ln -s "$OUT/good" "$file"
check "symbolic link" "$NOTHING, written" work other plugin
[ ! -L "$file" ] || bad "the link is still there"
none() { # name: the program runs without a cache
  n=$((n+1))
  "$R" --dynarmic --clean-env --timeout 60 "$OUT/program" work > "$OUT/out" 2> "$OUT/err" || { bad "$1: exit $?"; return; }
  [ ! -s "$OUT/err" ] || bad "$1: the cache was used"
}
chmod 770 "$D"; none "directory that others can write"; chmod 700 "$D"
ln -s "$D" "$OUT/link"; MACHO_RUN_CODE_CACHE_DIR=$OUT/link none "link to a directory"
[ "$(id -u)" = 0 ] || MACHO_RUN_CODE_CACHE_DIR=/usr none "directory of another user"
MACHO_RUN_CODE_CACHE=0 none "MACHO_RUN_CODE_CACHE=0"
MACHO_RUN_CODE_CACHE_SIZE=0 none "MACHO_RUN_CODE_CACHE_SIZE=0"
: > "$OUT/file"; MACHO_RUN_CODE_CACHE_DIR=$OUT/file/x none "no directory"

# Places where nothing can be written.
mkdir -m 500 "$OUT/closed"
[ "$(id -u)" = 0 ] || MACHO_RUN_CODE_CACHE_DIR=$OUT/closed check "read-only directory" "$NOTHING, not written" work
empty
check_small() { (ulimit -f 100; check "ulimit -f" "$NOTHING, not written" work; exit $fail); }
check_small || fail=$((fail+1))
if unshare -Urm true 2> /dev/null; then # a disk that is too small
  n=$((n+1)); mkdir "$OUT/full"
  MACHO_RUN_CODE_CACHE_DIR=$OUT/full unshare -Urm bash -c 'mount -t tmpfs -o size=200k,mode=700 none "$MACHO_RUN_CODE_CACHE_DIR" &&
    "$@" && [ "$(ls "$MACHO_RUN_CODE_CACHE_DIR")" = lock ]' _ "$R" --dynarmic --clean-env "$OUT/program" work other \
    > "$OUT/out" 2> "$OUT/err" && grep -q "not written" "$OUT/err" || bad "full disk"
fi

# Many at once, from no file to a complete one. Some are killed. The others give the right output.
parts=(work other plugin jit)
for part in "${parts[@]}"; do MACHO_RUN_CODE_CACHE=0 "$R" --dynarmic --clean-env "$OUT/program" $part > "$OUT/plain-$part"; done
for round in 1 2 3; do
  n=$((n+1)); pids=()
  for i in $(seq 0 39); do
    "$R" --dynarmic --clean-env --timeout 60 "$OUT/program" ${parts[i % 4]} > "$OUT/many-$i" 2> /dev/null & pids+=($!)
  done
  sleep 0.0$round; kill -9 "${pids[3]}" "${pids[14]}" "${pids[25]}" 2> /dev/null
  for i in $(seq 0 39); do
    wait "${pids[i]}" 2> /dev/null
    case $i in 3 | 14 | 25) ;; *) cmp -s "$OUT/many-$i" "$OUT/plain-${parts[i % 4]}" || bad "many at once: $i ${parts[i % 4]}";; esac
  done
done 2> "$OUT/killed"
check "after many" "$ANY" work

# The limit: other versions go first, then what was not used for the longest time. Other files stay.
empty
old=$D/0123456789abcdef-00000000000000000000000000000000
: > "$old"; : > "$D/unrelated-file"
check "old version" "$NOTHING, written" work
n=$((n+1)); { [ ! -e "$old" ] && [ -e "$D/unrelated-file" ]; } || bad "old version: not removed"
file=$(ls "$D"/*-* | grep -v unrelated); other=${file%-*}-0000000000000000000000000000000
for i in 1 2 3; do head -c 600000 /dev/zero > "$other$i"; touch -d "$i hours ago" "$other$i"; done
MACHO_RUN_CODE_CACHE_SIZE=2 check "limit" "$SOME in the file, $SOME usable, $SOME new, written" other
n=$((n+1))
{ [ -e "$file" ] && [ -e "${other}1" ] && [ ! -e "${other}3" ] && [ "$(cat "$D"/*-* | wc -c)" -le 2097152 ]; } ||
  { ls -la "$D"; bad "limit: wrong files"; }

echo "cache: $n checks, $fail failed"
[ $fail = 0 ]
