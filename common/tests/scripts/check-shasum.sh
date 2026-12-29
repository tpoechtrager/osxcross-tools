#!/bin/sh
#
# Checks that the build verifies its downloads on a system without sha256sum,
# shasum and sha256: fetch.sh must build common/tools/shasum.cpp and use it. A
# small tarball stands in for a library, so this needs no network. The real
# tarballs are tested by formats/third_party/check-third-party.sh.
#
# Usage: check-shasum.sh [<C++ compiler>]
#        (default: CXX, else clang++, else g++)

repo=$(cd "$(dirname "$0")/../../.." && pwd) || exit 1
cxx=${1:-${CXX:-$(command -v clang++ || echo g++)}}
if command -v gmake >/dev/null 2>&1; then gnuMake=gmake; else gnuMake="make"; fi

work=$(mktemp -d "${TMPDIR:-/tmp}/check-shasum.XXXXXX") || exit 1
work=$(cd "$work" && pwd -P) || exit 1
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

# Nothing of the caller's build. The tool needs the base library, which takes
# half a minute with one job.
unset MFLAGS OWN_SHASUM NO_DOWNLOAD
MAKEFLAGS=-j$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
export MAKEFLAGS

failures=0
checks=0

check() { # title expected actual
  checks=$((checks + 1))
  if [ "$2" = "$3" ]; then
    echo "ok   $1"
  else
    echo "FAIL $1"
    printf '  expected: %s\n  got:      %s\n' "$2" "$3"
    sed 's/^/  /' "$work/out"
    failures=$((failures + 1))
  fi
}

# A tree with links to common/, but with its own obj/ and third_party/, so that
# the tool is always built and nothing is written into the repository.
third=$work/common/formats/third_party
mkdir -p "$third/sample" "$work/bin" || exit 1
for file in "$repo"/common/*; do
  case ${file##*/} in
  formats | obj) ;;
  *) ln -s "$file" "$work/common/" || exit 1 ;;
  esac
done
for file in "$repo"/common/formats/*; do
  [ "${file##*/}" = third_party ] ||
    ln -s "$file" "$work/common/formats/" || exit 1
done
cp "$repo/common/formats/third_party/fetch.sh" \
  "$repo/common/formats/third_party/fetch-common.sh" "$third/" || exit 1

# The programs of the system without the checksum tools. A name that exists in
# two of the directories is linked once, and ln complains about the second.
for dir in /usr/bin /bin /usr/local/bin; do
  ln -s "$dir"/* "$work/bin/" 2>/dev/null
done
rm -f "$work/bin/sha256sum" "$work/bin/shasum" "$work/bin/sha256"

# The compiler and make may be in other directories.
compiler=$(command -v "${cxx%% *}") && make=$(command -v "$gnuMake") || {
  echo "check-shasum.sh: no $cxx or $gnuMake" >&2
  exit 1
}
case $cxx in
*" "*) compiler="$compiler ${cxx#* }" ;;
esac

# fetch <SHA-256> <compiler>: "passed" or "failed"; the output is in $work/out.
fetch() {
  rm -rf "$work/dest"
  printf 'SAMPLE_VERSION=1\nSAMPLE_SHA256=%s\nSAMPLE_URL=none\n' "$1" \
    > "$third/sample/sample.version"

  if env PATH="$work/bin" MAKE="$make" HOST_CXX="$2" \
      SAMPLE_SOURCE="$work/sample.tar.gz" sh "$third/fetch.sh" sample \
      "$work/download" "$work/dest" > "$work/out" 2>&1; then
    echo passed
  else
    echo failed
  fi
}

says() { grep -q -F -- "$1" "$work/out" && echo yes || echo no; }
unpacked() { [ -f "$work/dest/file" ] && echo yes || echo no; }

mkdir "$work/sample-1" && echo content > "$work/sample-1/file" &&
  (cd "$work" && tar cf - sample-1 | gzip > sample.tar.gz) || exit 1
wrong=0000000000000000000000000000000000000000000000000000000000000000

check "no compiler" failed "$(fetch $wrong no-such-compiler)"
check "no compiler: message" yes "$(says "cannot build the checksum tool")"

check "wrong checksum" failed "$(fetch $wrong "$compiler")"
check "wrong checksum: the tool was built" yes \
  "$([ -x "$third/download/shasum" ] && echo yes || echo no)"
check "wrong checksum: message" yes "$(says "expected $wrong")"
check "wrong checksum: nothing unpacked" no "$(unpacked)"

# One million times "a", a test vector of FIPS 180.
tool=$third/download/shasum
check "digest of a large file" \
  cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0 \
  "$(head -c 1000000 /dev/zero | tr '\0' a | "$tool" - 2>&1 | cut -d ' ' -f 1)"

right=$("$tool" "$work/sample.tar.gz" 2>/dev/null | cut -d ' ' -f 1)
check "right checksum" passed "$(fetch "${right:-none}" "$compiler")"
check "right checksum: unpacked" yes "$(unpacked)"
check "right checksum: the tool is not built again" no \
  "$(says "building the checksum tool")"

echo "check-shasum: $checks checks, $failures failed"
[ "$failures" = 0 ]
