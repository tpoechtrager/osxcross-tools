#!/usr/bin/env bash
# Tests src/macho-runtime/fetch.sh: downloads and unpacked directories of builds that run at the same time or were
# interrupted. A curl in PATH stands in for the real one, so no network is used. Run: tests/fetch-test.sh
B=$(cd "$(dirname "$0")/.." && pwd)
. "$B/src/macho-runtime/fetch.sh"
T=$(mktemp -d "${TMPDIR:-/tmp}/fetch-test.XXXXXX") || exit 1
trap 'touch "$T/release"; wait; rm -rf "$T"' EXIT
fail=0

check() { # DESCRIPTION COMMAND...
  local what=$1
  shift
  if "$@"; then echo "ok   $what"; else echo "FAIL $what"; fail=$((fail + 1)); fi
}
absent() { [ ! -e "$1" ]; }
same() { cmp -s "$1" "$2"; }

# curl -fsSL -o FILE URL: URL is the name of a file in $T. It writes the first half, then, for a URL that starts with
# "gate-", creates $T/started and waits for $T/release before it writes the rest. "broken" fails after the first half.
mkdir "$T/bin" "$T/out"
cat >"$T/bin/curl" <<'EOF'
#!/bin/sh
src=$T/${4##*/}
echo "$3" >>"$T/targets"
head -c 1000 "$src" >"$3" || exit 22
case $4 in
  *gate-*)
    : >"$T/started"
    n=0
    while [ ! -e "$T/release" ] && [ $n -lt 600 ]; do sleep 0.05; n=$((n + 1)); done
    ;;
  *broken) exit 18 ;;
esac
tail -c +1001 "$src" >>"$3"
EOF
chmod +x "$T/bin/curl"
export T
PATH=$T/bin:$PATH

head -c 3000 /dev/zero | tr '\0' a >"$T/data"
cp "$T/data" "$T/gate-data"
cp "$T/data" "$T/broken"
head -c 3000 /dev/zero | tr '\0' b >"$T/other"
sum=$(sha256_of "$T/data")
file=$T/out/archive

# A download that runs while another one of the same file starts and ends.
fetch_archive "$file" "$sum" gate-data 2>/dev/null &
first=$!
n=0
while [ ! -e "$T/started" ] && [ $n -lt 600 ]; do sleep 0.05; n=$((n + 1)); done
check "a download that runs does not have the final name" absent "$file"
check "a second download succeeds" fetch_archive "$file" "$sum" data 2>/dev/null
check "and gives the complete file" same "$file" "$T/data"
touch "$T/release"
check "the first download succeeds, too" wait $first
check "the file is complete" same "$file" "$T/data"
check "each download had a name of its own" [ "$(sort -u "$T/targets" | wc -l)" -eq 2 ]
check "no temporary file is left" [ "$(ls "$T/out" | wc -l)" -eq 1 ]

: >"$T/targets"
check "a complete file is not downloaded again" fetch_archive "$file" "$sum" data 2>/dev/null
check "and curl does not run for it" [ ! -s "$T/targets" ]
head -c 1000 "$T/data" >"$file" # left over from an interrupted build
check "a partial file is downloaded again" fetch_archive "$file" "$sum" data 2>/dev/null
check "and is complete" same "$file" "$T/data"

rm "$file"
check "a wrong checksum fails" eval '! fetch_archive "$file" "$sum" other 2>/dev/null'
check "a broken download fails" eval '! fetch_archive "$file" "$sum" broken 2>/dev/null'
check "they leave no file" [ -z "$(ls "$T/out")" ]
check "the next URL is tried" fetch_archive "$file" "$sum" broken other data 2>/dev/null
check "and gives the file" same "$file" "$T/data"

# Unpacked directories: "marker" says that one is complete.
unpacked() { # DIRECTORY CONTENT
  mkdir "$1" && echo "$2" >"$1/marker"
}
unpacked "$T/new" one
check "a directory is installed" install_dir "$T/new" "$T/dest" marker
check "with its content" [ "$(cat "$T/dest/marker")" = one ]
unpacked "$T/new" two
check "a complete destination succeeds" install_dir "$T/new" "$T/dest" marker
check "and is not replaced" [ "$(cat "$T/dest/marker")" = one ]
check "nor does it get the new directory" absent "$T/dest/new"
check "which is removed" absent "$T/new"
rm "$T/dest/marker"
echo partial >"$T/dest/left-over"
unpacked "$T/new" three
check "an incomplete destination is replaced" install_dir "$T/new" "$T/dest" marker
check "by the new one" [ "$(cat "$T/dest/marker")" = three ]
check "without the left-over" absent "$T/dest/left-over"

# Another build installs its directory between the check and the mv, which then moves into it.
rm -rf "$T/dest"
unpacked "$T/new" four
mv() {
  unpacked "$T/dest" other
  command mv "$@"
}
check "a destination that appears meanwhile succeeds" install_dir "$T/new" "$T/dest" marker
unset -f mv
check "and is kept" [ "$(cat "$T/dest/marker")" = other ]
check "without the new directory in it" absent "$T/dest/new"

echo "fetch-test: $fail failed"
[ $fail = 0 ]
