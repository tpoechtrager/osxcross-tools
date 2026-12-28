#!/usr/bin/env bash
# The messages about a runtime that is missing (tests/selftest/runtime-choice.c): a program then runs with that of
# another platform, or not at all. Run: tests/runtime-choice.sh. Needs the runtimes of x86_64, x86_64-macos, arm64,
# arm64-macos and i386. The runs use --unicorn: the choice of the runtime does not depend on the mode. MACHO_RUN_LOADER
# is another loader to test.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-x86_64}
. "$(dirname "$0")/../env.sh"
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # of dynarmic, not that of the user
OUT=${RUNTIME_CHOICE_OUT:-$TMPDIR/runtime-choice}; T=$OUT/tree
why=$("$B/tests/have-runtime.sh" x86_64:ios-sim x86_64:macos arm64 arm64:macos i386) || { echo "runtime-choice: skipped, $why"; exit 0; }
mkdir -p "$OUT"
RT=${MACHO_RUN_BUILD_DIR:-$B/build}/macho-runtime
LOADER=${MACHO_RUN_LOADER:-$B/build/loader/macho-run}

# build <name> <arch> <platform> [option]...
build() {
  local name=$1 arch=$2 platform=$3; shift 3
  env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$arch MACHO_RUN_PLATFORM=$platform "$B/tests/clang-ref" -w -O2 \
    -fuse-ld="$LD" "$B/tests/selftest/runtime-choice.c" -o "$OUT/$name" "$@" || { echo "runtime-choice: cannot build $name"; exit 1; }
}
build x86_64-macos x86_64 macos
build x86_64-sim x86_64 ios-sim
# A minimum of macOS 10.13 or older: LC_VERSION_MIN_MACOSX, whose runtime has no fallback.
build x86_64-old x86_64 macos -target x86_64-apple-macos10.13
build arm64-macos arm64 macos
build arm64-ios arm64 ios
build arm64e arm64e macos
build i386 i386 macos
build stat x86_64 macos -DUSE_STAT
build undefined x86_64 macos -DUSE_UNDEFINED -Wl,-undefined,dynamic_lookup
# Programs that need a framework and a library that no runtime has.
QUARTZ=/System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore
build QuartzCore x86_64 macos -dynamiclib -install_name $QUARTZ
build graphical x86_64 macos "$OUT/QuartzCore"
build libabsent.dylib x86_64 macos -dynamiclib -install_name /usr/lib/libabsent.dylib
build absent x86_64 macos "$OUT/libabsent.dylib"
# The same i386 program as one for the iOS simulator: LC_VERSION_MIN_MACOSX (0x24) becomes LC_VERSION_MIN_IPHONEOS.
cp "$OUT/i386" "$OUT/i386-sim"
at=$(LC_ALL=C grep -abo -P '\x24\x00\x00\x00\x10\x00\x00\x00' "$OUT/i386-sim" | head -1 | cut -d: -f1)
[ -n "$at" ] && printf '\045' | dd of="$OUT/i386-sim" bs=1 seek="$at" conv=notrunc 2> /dev/null ||
  { echo "runtime-choice: no LC_VERSION_MIN_MACOSX in the i386 program"; exit 1; }

# tree <checkout | package> <runtime>...: a macho-run directory with these runtimes only, as links. A release package
# has no sources.
tree() {
  local kind=$1 r; shift
  rm -rf "${T:?}"
  mkdir -p "$T/build/loader" "$T/build/macho-runtime"
  cp "$LOADER" "$T/build/loader/macho-run"
  for r; do ln -s "$RT/$r" "$T/build/macho-runtime/$r"; done
  if [ "$kind" = checkout ]; then
    mkdir -p "$T/src/macho-runtime"
    ln -s "$B/src/macho-runtime/build-all.sh" "$T/src/macho-runtime/"
  fi
}

n=0; fail=0
# t <description> <exit code> <standard error> <command>...
t() {
  local what=$1 status=$2 expected=$3 rc err
  shift 3
  n=$((n+1))
  "$@" > "$OUT/out" 2> "$OUT/err"; rc=$?
  err=$(cat "$OUT/err")
  if [ $rc != "$status" ] || [ "$err" != "$expected" ]; then
    echo "FAIL $what: status $rc, expected $status"
    printf -- '--- expected:\n%s\n--- got:\n%s\n' "$expected" "$err"
    fail=$((fail+1))
  fi
}

R=("$T/build/loader/macho-run" --unicorn --timeout 60)
# warning <missing> <used> <platform of the used one> <variant>
warning() {
  printf 'macho-run: warning: the runtime %s is missing, using %s (%s) instead\nmacho-run: build it with: MACHO_RUN_VARIANTS="%s" make rt' "$@"
}
X86=$(warning x86_64-macos x86_64 "iOS simulator" x86_64:macos)
ARM=$(warning arm64-macos arm64 iOS arm64:macos)

tree checkout x86_64 x86_64-macos arm64 arm64-macos i386-macos
for p in x86_64-macos x86_64-sim arm64-macos arm64-ios i386 stat; do
  t "$p, its runtime is there" 42 "" "${R[@]}" "$OUT/$p"
done
t "undefined symbol, its runtime is there" 118 \
  "macho-run: $OUT/undefined: undefined symbol _mrun_not_there (the C library of macho-run does not have it)" \
  "${R[@]}" "$OUT/undefined"
t "a framework for graphical programs" 118 "macho-run: \"graphical\" needs a framework that macho-run does not provide: QuartzCore
  program: $OUT/graphical
  library: $QUARTZ
  runtime: $T/build/macho-runtime/x86_64-macos
  Programs with a graphical interface do not run in macho-run." "${R[@]}" "$OUT/graphical"
t "a library that is not there" 118 "macho-run: \"absent\" needs a library that macho-run does not provide: libabsent.dylib
  program: $OUT/absent
  library: /usr/lib/libabsent.dylib
  runtime: $T/build/macho-runtime/x86_64-macos" "${R[@]}" "$OUT/absent"

tree checkout x86_64 arm64 i386-macos
t "x86_64 without x86_64-macos" 42 "$X86" "${R[@]}" "$OUT/x86_64-macos"
t "arm64 without arm64-macos" 42 "$ARM" "${R[@]}" "$OUT/arm64-macos"
t "x86_64 iOS simulator program" 42 "" "${R[@]}" "$OUT/x86_64-sim"
t "arm64 iOS program" 42 "" "${R[@]}" "$OUT/arm64-ios"
t "MACHO_RUN_QUIET=1" 42 "" env MACHO_RUN_QUIET=1 "${R[@]}" "$OUT/x86_64-macos"
t "undefined symbol of the other platform" 118 "$X86
macho-run: $OUT/stat: undefined symbol _stat\$INODE64 (probably because the runtime x86_64-macos is missing; build it with: MACHO_RUN_VARIANTS=\"x86_64:macos\" make rt)" \
  "${R[@]}" "$OUT/stat"
t "i386 simulator program" 42 "macho-run: warning: there is no runtime i386-ios-sim, using i386-macos (macOS) instead" \
  "${R[@]}" "$OUT/i386-sim"
t "arm64e without arm64e-macos and arm64-macos" 42 \
  "$ARM
macho-run: pointer authentication is not performed for this arm64e program (no runtime arm64e-macos; build it with: MACHO_RUN_VARIANTS=\"arm64e:macos\" make rt)" \
  "${R[@]}" "$OUT/arm64e"

# The programs that the program starts: one warning, and their environment has nothing new.
for how in spawn exec; do
  t "$how: one warning" 42 "$X86" "${R[@]}" --clean-env --env A=1 "$OUT/x86_64-macos" $how
  cp "$OUT/out" "$OUT/env-missing"
  t "$how, MACHO_RUN_QUIET=1" 42 "" env MACHO_RUN_QUIET=1 "${R[@]}" --clean-env --env A=1 "$OUT/x86_64-macos" $how
  tree checkout x86_64 x86_64-macos arm64 i386-macos
  t "$how with the runtime" 42 "" "${R[@]}" --clean-env --env A=1 "$OUT/x86_64-macos" $how
  n=$((n+1))
  if ! cmp -s "$OUT/env-missing" "$OUT/out"; then
    echo "FAIL $how: the environment of the programs differs"; diff "$OUT/out" "$OUT/env-missing"; fail=$((fail+1))
  fi
  tree checkout x86_64 arm64 i386-macos
done

tree package x86_64 arm64 i386-macos
t "package without x86_64-macos" 42 "macho-run: warning: the runtime x86_64-macos is missing, using x86_64 (iOS simulator) instead
macho-run: this package does not contain it" "${R[@]}" "$OUT/x86_64-macos"

t "macOS 10.13 program without x86_64-macos" 118 \
  "macho-run: cannot read $T/build/macho-runtime/x86_64-macos/libsystem: the runtime x86_64-macos is missing; this package does not contain it" \
  "${R[@]}" "$OUT/x86_64-old"

tree checkout arm64
t "no runtime for x86_64" 118 \
  "macho-run: cannot read $T/build/macho-runtime/x86_64/libsystem: the runtime x86_64-macos is missing; build it with: MACHO_RUN_VARIANTS=\"x86_64:macos\" make rt" \
  "${R[@]}" "$OUT/x86_64-macos"
tree package arm64
t "package without any x86_64 runtime" 118 \
  "macho-run: cannot read $T/build/macho-runtime/x86_64/libsystem: the runtime x86_64-macos is missing; this package does not contain it" \
  "${R[@]}" "$OUT/x86_64-macos"

rm -rf "${T:?}"
echo "runtime-choice: $n checks, $fail failed"
[ $fail = 0 ]
