#!/usr/bin/env bash
# Tests src/macho-runtime/fetch.sh: downloads and unpacked directories of builds that run at the same time or were
# interrupted, and the checksum tools. A curl in PATH stands in for the real one, so no network is used. The shasum of
# common/ is built once, into a temporary directory. Run: tests/fetch-test.sh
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

# Checksum tools. $T/nosha has the programs of the system without sha256sum, shasum and sha256. $T/alone is a macho-run
# without common/ next to it. $T/repo has common/ as links, but no obj/, so the tool is built and obj/ stays in $T.
mkdir -p "$T/nosha" "$T/alone/macho-run/src/macho-runtime" "$T/repo/macho-run/src/macho-runtime" "$T/repo/common"
programs=()
for f in /usr/bin/* /bin/* /usr/local/bin/*; do
  case ${f##*/} in
    sha256sum | shasum | sha256) ;;
    *) programs+=("$f") ;;
  esac
done
ln -s "${programs[@]}" "$T/nosha/" 2>/dev/null # a name that is in two directories: ln complains about the second
cp "$B/src/macho-runtime/fetch.sh" "$T/alone/macho-run/src/macho-runtime/"
cp "$B/src/macho-runtime/fetch.sh" "$T/repo/macho-run/src/macho-runtime/"
for f in "$B"/../common/*; do
  [ "${f##*/}" = obj ] || ln -s "$(cd "$B/.." && pwd)/common/${f##*/}" "$T/repo/common/"
done

# One directory per checksum program with a fake of it, which takes only the arguments that fetch.sh should pass.
cat >"$T/real-sha256" <<EOF
#!/usr/bin/env bash
PATH='$PATH'
. '$B/src/macho-runtime/fetch.sh'
sha256_of "\$1"
EOF
chmod +x "$T/real-sha256"
fake() { # NAME ARGUMENTS SUFFIX
  mkdir "$T/only-$1"
  cat >"$T/only-$1/$1" <<EOF
#!/bin/sh
args=
while [ \$# -gt 1 ]; do args="\$args\$1 "; shift; done
[ "\$args" = "$2" ] || exit 2
echo "\$('$T/real-sha256' "\$1")$3"
EOF
  chmod +x "$T/only-$1/$1"
}
fake sha256sum "" "  -"
fake shasum "-a 256 " "  -"
fake sha256 "-q " ""

# fetch_in <PATH after the fake curl> <macho-run> <file> <sha256> <url>...: fetch_archive in a new shell; its messages
# are added to $T/log.
fetch_in() {
  local path=$1 dir=$2
  shift 2
  env PATH="$T/bin:$path" MACHO_RUN_TMP="$T/tmp" bash -c 'set -e; . "$0/src/macho-runtime/fetch.sh"; fetch_archive "$@"' \
    "$dir" "$@" 2>>"$T/log"
}
says() { grep -qF -- "$1" "$T/log"; }
silent_on() { ! says "$1"; }
fails() { ! "$@"; }
out=$T/sums
mkdir "$out"

for tool in sha256sum shasum sha256; do
  p=$T/only-$tool:$T/nosha
  check "$tool alone, without common/" fetch_in "$p" "$T/alone/macho-run" "$out/$tool" "$sum" data
  check "$tool: a wrong checksum fails" fails fetch_in "$p" "$T/alone/macho-run" "$out/$tool-bad" "$sum" other
  check "$tool: and leaves no file" absent "$out/$tool-bad"
done

: >"$T/log"
: >"$T/targets"
check "no tool, no common/: fails" fails fetch_in "$T/nosha" "$T/alone/macho-run" "$out/none" "$sum" data gate-data
check "and says why" says "which builds one, is missing"
check "not a wrong checksum" silent_on "wrong checksum"
check "the other URL is not tried" [ "$(wc -l <"$T/targets")" -eq 1 ]
check "nothing is accepted" absent "$out/none"
check "a file that is there is not accepted" fails fetch_in "$T/nosha" "$T/alone/macho-run" "$out/sha256" "$sum" data
check "but it is kept" same "$out/sha256" "$T/data"

# A sha256sum that prints nothing and succeeds.
mkdir "$T/silent"
printf '#!/bin/sh\n' >"$T/silent/sha256sum"
chmod +x "$T/silent/sha256sum"
: >"$T/log"
: >"$T/targets"
check "an empty computed checksum fails" fails fetch_in "$T/silent:$T/nosha" "$T/alone/macho-run" "$out/sha256" "$sum" data
check "as one that cannot be computed" says "cannot compute the SHA-256"
: >"$T/log"
check "an empty expected checksum fails" fails fetch_in "$T/only-sha256sum:$T/nosha" "$T/alone/macho-run" \
  "$out/sha256" "" data
check "and says why" says "no SHA-256 to check"
check "neither downloads anything" [ ! -s "$T/targets" ]

: >"$T/log"
: >"$T/targets"
caller_cxx=${HOST_CXX-}
export HOST_CXX=no-such-compiler
check "no compiler: fails" fails fetch_in "$T/nosha" "$T/repo/macho-run" "$out/cxx" "$sum" data gate-data
export HOST_CXX="$caller_cxx"
check "and says why" says "cannot build the checksum tool"
check "not a wrong checksum" silent_on "wrong checksum"
check "the other URL is not tried" [ "$(wc -l <"$T/targets")" -eq 1 ]
check "nothing is accepted" absent "$out/cxx"

# Two downloads need the tool at the same time. The MAKEFLAGS are those of a make with CXX=false.
: >"$T/log"
export MAKEFLAGS=' -- CXX=false'
fetch_in "$T/nosha" "$T/repo/macho-run" "$out/one" "$sum" data &
one=$!
fetch_in "$T/nosha" "$T/repo/macho-run" "$out/two" "$sum" data &
two=$!
check "no tool: the first download succeeds" wait $one
check "and the second" wait $two
unset MAKEFLAGS
check "the tool is built once" [ "$(grep -c "building the checksum tool" "$T/log")" -eq 1 ]
check "below MACHO_RUN_TMP" [ -x "$T/tmp/shasum/shasum" ]
: >"$T/log"
check "the built tool: a wrong checksum fails" fails fetch_in "$T/nosha" "$T/repo/macho-run" "$out/bad" "$sum" other
check "with that message" says "wrong checksum"
check "and leaves no file" absent "$out/bad"
# As in the recipes of src/loader/Makefile: sh and a relative path in FETCH_SH_DIR. eval instead of "." leaves BASH_SOURCE unset, as in
# dash, also where sh is bash.
recipe='cd "$1" && FETCH_SH_DIR=src/macho-runtime && eval "$(cat $FETCH_SH_DIR/fetch.sh)" && cd / &&
  fetch_archive "$2" "$3" data'
check "sh with FETCH_SH_DIR finds common/" env PATH="$T/bin:$T/nosha" MACHO_RUN_TMP="$T/tmp" \
  sh -c "$recipe" sh "$T/repo/macho-run" "$out/sh" "$sum" 2>/dev/null

echo "fetch-test: $fail failed"
[ $fail = 0 ]
