#!/bin/sh
#
# Tests make-table.sh and generate-manifest.py with small synthetic inputs.
#
# Usage: check-known-archives.sh
#
# PYTHON is the Python 3 to use (default: python3). A clean run prints
# nothing and exits with status 0.

set -u

here=$(cd "$(dirname "$0")" && pwd)
python=${PYTHON:-python3}
make=$here/make-table.sh
generate=$here/generate-manifest.py
work=$(mktemp -d "${TMPDIR:-/tmp}/known-archives.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
status=0
tab=$(printf '\t')

bad() {
  echo "check-known-archives.sh: $*" 1>&2
  status=1
}

# expect_ok <description> <command...>
expect_ok() {
  desc=$1
  shift
  "$@" > "$work/out" 2>&1 || bad "$desc: failed: $(cat "$work/out")"
}

# expect_fail <description> <message> <command...>: fails with the message.
expect_fail() {
  desc=$1
  want=$2
  shift 2

  if "$@" > "$work/out" 2>&1; then
    bad "$desc: did not fail"
  elif ! grep -q -F "$want" "$work/out"; then
    bad "$desc: no \"$want\" in: $(cat "$work/out")"
  fi
}

# rep <character> <count>
rep() {
  printf '%*s' "$2" '' | tr ' ' "$1"
}

# row <size> <sha256> <sha1> <sources> <name>
row() {
  printf '%s\t%s\t%s\tXcode\t1.0\t1A1\t%s\t%s\n' "$1" "$2" "$3" "$4" "$5"
}

s256=$(rep a 64)
s256b=$(rep b 64)
s1=$(rep c 40)
s1b=$(rep d 40)

# make-table.sh: the table is sorted by size and written only on a change.
{
  echo '# comment'
  row 9000000000 "$s256" - own,xcr big.dmg
  echo
  row 5 - "$s1" xcr small.dmg
  row 7 "$s256b" "$s1b" own,xcr other.dmg
} > "$work/m.tsv"
expect_ok "make-table" sh "$make" "$work/m.tsv" "$work/out1"
inc=$work/out1/known-archives.inc

if [ "$(grep -c '^  {' "$inc")" -ne 3 ] ||
   ! grep -q 'KnownArchiveCount = 3;' "$inc"; then
  bad "make-table: not three entries in the table"
fi

order=$(grep '^  {' "$inc" | sed 's/ULL.*//; s/^  {//' | tr '\n' ' ')
[ "$order" = "5 7 9000000000 " ] || bad "make-table: order is $order"

if ! grep -q "{5ULL, nullptr, \"$s1\"," "$inc" ||
   ! grep -q "{9000000000ULL, \"$s256\", nullptr," "$inc"; then
  bad "make-table: a missing hash is not nullptr"
fi

touch "$work/mark"
sleep 1
expect_ok "make-table again" sh "$make" "$work/m.tsv" "$work/out1"
[ -z "$(find "$inc" -newer "$work/mark")" ] ||
  bad "make-table: the table was written again without a change"

# An empty manifest gives an empty table.
echo '# only a comment' > "$work/empty.tsv"
expect_ok "empty manifest" sh "$make" "$work/empty.tsv" "$work/out2"
grep -q 'KnownArchiveCount = 0;' "$work/out2/known-archives.inc" ||
  bad "make-table: an empty manifest has entries"

# Malformed manifests.
try() {
  printf '%s\n' "$2" > "$work/bad.tsv"
  expect_fail "make-table: $1" "$3" sh "$make" "$work/bad.tsv" "$work/out3"
}

try "seven fields" "5${tab}-${tab}$s1${tab}Xcode${tab}1.0${tab}1A1${tab}xcr" \
  "expected 8 fields"
try "size" "$(row 0 - "$s1" xcr a.dmg)" "invalid size"
try "SHA-256" "$(row 5 abc "$s1" xcr a.dmg)" "invalid SHA-256"
try "SHA-1" "$(row 5 - abc xcr a.dmg)" "invalid SHA-1"
try "no hash" "$(row 5 - - xcr a.dmg)" "no hash"
try "sources" "$(row 5 - "$s1" maybe a.dmg)" "invalid sources"
try "quote" "$(row 5 - "$s1" xcr 'a"b.dmg')" "quote or backslash"
try "same hash twice" "$(row 5 - "$s1" xcr a.dmg; row 6 - "$s1" xcr b.dmg)" \
  "again"
try "same size, other algorithm" \
  "$(row 5 - "$s1" xcr a.dmg; row 5 "$s256" - own b.dmg)" \
  "another hash algorithm"
expect_fail "missing manifest" "cannot read" sh "$make" "$work/none.tsv" \
  "$work/out3"

# generate-manifest.py. Releases: 3.1 (file with SHA-256 and SHA-1), 4.2 (no
# file), 5.0 beta without SHA-1, 6.0 (signed range), 3.2 (a file with another
# SHA-1 is not matched) and 3.3 (SHA-1 but no size).
sha_a=$(rep a 40)
sha_b=$(rep b 40)
sha_c=$(rep c 40)
sha_d=$(rep d 40)
sha_e=$(rep e 40)
sha_f=$(rep f 40)
cat > "$work/data.json" <<JSON
[
 {"name": "Xcode", "version": {"number": "3.1", "build": "9M2199",
   "release": {"release": true}}, "checksums": {"sha1": "$sha_a"},
   "links": {"download": {"size": 100, "url": "https://x/y/three.dmg"}}},
 {"name": "Xcode", "version": {"number": "4.2", "build": "4D199",
   "release": {"release": true}}, "checksums": {"sha1": "$sha_b"},
   "links": {"download": {"size": 250, "url": "https://x/y/four.dmg"}}},
 {"name": "Xcode", "version": {"number": "5.0", "build": "5A1412",
   "release": {"gmSeed": 1}}, "links": {"download": {"size": 7, "url": "u"}}},
 {"name": "Xcode", "version": {"number": "6.0", "build": "6A300",
   "release": {"release": true}}, "checksums": {"sha1": "$sha_c"},
   "links": {"download": {"size": 300, "url": "https://x/six.dmg"}}},
 {"name": "Xcode", "version": {"number": "3.2", "build": "10A432",
   "release": {"release": true}}, "checksums": {"sha1": "$sha_d"},
   "links": {"download": {"size": 400, "url": "https://x/y/three2.dmg"}}},
 {"name": "Xcode", "version": {"number": "3.3", "build": "1",
   "release": {"release": true}}, "checksums": {"sha1": "$sha_e"}},
 {"name": "Xcode", "version": {"number": "5.1", "build": "5B130a",
   "release": {"beta": 5}}, "checksums": {"sha1": "$sha_f"},
   "links": {"download": {"size": 500, "url": "https://x/y/five.dmg"}}}
]
JSON
{
  echo "$(rep f 64)  three.dmg"
  echo "$(rep 9 64)  stray.dmg"
} > "$work/sums256.txt"
{
  echo "$sha_a  three.dmg"
  echo "$sha_c  stray.dmg"
} > "$work/sums1.txt"
printf '100\tthree.dmg\n333\tstray.dmg\n' > "$work/sizes.txt"

gen() {
  "$python" -I "$generate" --checksums "$work/sums256.txt" \
    --sha1 "$work/sums1.txt" --sizes "$work/sizes.txt" \
    --releases "$work/data.json" --output "$work/gen.tsv" "$@"
}

expect_ok "generate" gen
want=$(printf '%s\n' \
  "100${tab}$(rep f 64)${tab}$sha_a${tab}Xcode${tab}3.1${tab}9M2199${tab}own,xcr${tab}three.dmg" \
  "250${tab}-${tab}$sha_b${tab}Xcode${tab}4.2${tab}4D199${tab}xcr${tab}four.dmg" \
  "400${tab}-${tab}$sha_d${tab}Xcode${tab}3.2${tab}10A432${tab}xcr${tab}three2.dmg" \
  "500${tab}-${tab}$sha_f${tab}Xcode${tab}5.1 beta 5${tab}5B130a${tab}xcr${tab}five.dmg")
got=$(grep -v '^#' "$work/gen.tsv")
[ "$got" = "$want" ] || bad "generate: unexpected manifest: $got"
grep -q -F 'not matched by SHA-1: stray.dmg (333 bytes)' "$work/out" ||
  bad "generate: the unmatched file is not reported"
grep -q -F 'not added, no size: Xcode 3.3' "$work/out" ||
  bad "generate: the release without a size is not reported"
expect_ok "make-table of the generated manifest" sh "$make" "$work/gen.tsv" \
  "$work/out4"

# The file name decides nothing: the same file under another name is found.
sed 's/three\.dmg/renamed.dmg/' "$work/sums256.txt" > "$work/s256r.txt"
sed 's/three\.dmg/renamed.dmg/' "$work/sums1.txt" > "$work/s1r.txt"
printf '100\trenamed.dmg\n333\tstray.dmg\n' > "$work/sizesr.txt"
expect_ok "generate renamed" gen --checksums "$work/s256r.txt" \
  --sha1 "$work/s1r.txt" --sizes "$work/sizesr.txt"
grep -q "own,xcr${tab}renamed.dmg" "$work/gen.tsv" ||
  bad "generate: the renamed file is not found by its SHA-1"

# A size is missing, and two sizes need different hashes.
printf '333\tstray.dmg\n' > "$work/nosize.txt"
expect_fail "no size" "has a SHA-1 but no size" gen --sizes "$work/nosize.txt"
printf '250\tstray.dmg\n100\tthree.dmg\n' > "$work/sizes250.txt"
sed 's/"size": 250/"size": 100/' "$work/data.json" > "$work/data100.json"
expect_fail "same size, other hash" "need different hashes" gen \
  --releases "$work/data100.json"
printf 'nonsense\n' > "$work/badsums.txt"
expect_fail "bad checksum list" "invalid line" gen --checksums "$work/badsums.txt"

exit $status
