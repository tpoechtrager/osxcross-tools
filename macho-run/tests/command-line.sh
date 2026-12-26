#!/bin/sh
# What macho-run says without running a program: --version, and files that are not a Mach-O binary. It needs no runtime,
# SDK or native mode, and runs on Linux, macOS and FreeBSD. Run: tests/command-line.sh. MACHO_RUN_LOADER is another
# loader to test.
B=$(cd "$(dirname "$0")/.." && pwd) || exit 1
R=${MACHO_RUN_LOADER:-$B/macho-run}
OUT=$(mktemp -d "${TMPDIR:-/tmp}/command-line.XXXXXX") || exit 1
trap 'rm -rf "$OUT"' EXIT
trap 'exit 1' HUP INT TERM
unset MACHO_RUN_QUIET MACHO_RUN_UNICORN MACHO_RUN_UNICORN_LIB MACHO_RUN_OS_VERSION

n=0; fail=0
check() { # description, then a command that succeeds if the check passes
  name=$1; shift
  n=$((n+1))
  "$@" || { fail=$((fail+1)); echo "FAIL $name"; sed 's/^/  stdout: /' "$OUT/out"; sed 's/^/  stderr: /' "$OUT/err"; }
}
run() { # command...: sets rc and writes $OUT/out and $OUT/err
  "$@" > "$OUT/out" 2> "$OUT/err"; rc=$?
}
line() { sed -n "$1p" "$OUT/out"; }
matches() { printf '%s\n' "$1" | grep -qE "$2"; }

# --version, also through the links.
ln -s "$R" "$OUT/other-name"
ln -s "$R" "$OUT/macho-binfmt"
for loader in "$R" "$OUT/other-name" "$OUT/macho-binfmt"; do
  run "$loader" --version
  check "--version of $loader: status" [ $rc = 0 ]
  check "--version of $loader: no error output" [ ! -s "$OUT/err" ]
  check "--version of $loader: first line" matches "$(line 1)" \
    '^macho-run ([0-9a-f]{8} \((modified; )?|unknown commit \()built [0-9]{4}-[0-9]{2}-[0-9]{2}\)$'
  case $(line 1) in
    *"unknown commit"*) unicorn=2;;
    *)
      unicorn=3
      check "--version of $loader: link" matches "$(line 2)" \
        "^https://github.com/tpoechtrager/osxcross-tools/commit/$(line 1 | cut -c11-18)[0-9a-f]{32}\$";;
  esac
  check "--version of $loader: Unicorn" matches "$(line $unicorn)" '^Unicorn( [0-9]+\.[0-9]+\.[0-9]+|: none \(.*\))$'
done
# A loader that has Unicorn linked in does not look for the library.
run env MACHO_RUN_UNICORN_LIB="$OUT/no-such-library" "$R" --version
check "--version without the Unicorn library: status" [ $rc = 0 ]
check "--version without the Unicorn library" grep -qE '^Unicorn( [0-9]|: none)' "$OUT/out"
run "$R" --version=1
check "--version with a value" [ $rc = 2 ]

# Another file than a Mach-O binary: no word about a mode or an architecture.
echo text > "$OUT/text"
: > "$OUT/empty"
{ printf '\177ELF\002\001\001'; dd if=/dev/zero bs=1 count=57 2> /dev/null; } > "$OUT/elf"
modes="default --unicorn"
[ "$(uname -s)" != Linux ] || modes="$modes --native"
for f in text empty elf; do
  for o in $modes; do
    [ $o != default ] || o=
    run "$R" $o "$OUT/$f"
    check "$f $o: status" [ $rc = 118 ]
    check "$f $o: message" [ "$(cat "$OUT/err")" = "macho-run: $OUT/$f: not a Mach-O binary" ]
    check "$f $o: no output" [ ! -s "$OUT/out" ]
  done
done
# After the program, --version is an argument of the program.
run "$R" "$OUT/text" --version
check "--version of a program" [ $rc = 118 ]

echo "command-line: $n checks, $fail failed"
[ $fail = 0 ]
