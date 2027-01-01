#!/usr/bin/env bash
# Tests of the rules of src/loader/Makefile for dynarmic: which builds have it, an interrupted extraction of Boost
# leaves no directory that looks complete, a DYNARMIC_COMMIT that is not one hash is refused, and the pinned commit is
# fetched without asking for a newer one. Programs in PATH stand in for those of the network and the archive, nothing
# is fetched or built. Run: tests/dynarmic/build-rules.sh (x86_64 Linux)
B=$(cd "$(dirname "$0")/../.." && pwd)
[ "$(uname -s)-$(uname -m)" = Linux-x86_64 ] || { echo "build-rules: skipped, dynarmic builds only on x86_64 Linux"; exit 0; }
T=$(mktemp -d "${TMPDIR:-/tmp}/build-rules.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
mkdir "$T/bin" "$T/tmp"
fail=0

# The checksum of the archive, as the Makefile has it.
sum=$(sed -n 's/^\t  \([0-9a-f]\{64\}\) \\$/\1/p' "$B/src/loader/Makefile")
printf '#!/bin/sh\necho "%s  $1"\n' "$sum" > "$T/bin/sha256sum"
# tar -C DIR: writes version.hpp and fails, as if it were interrupted there.
cat > "$T/bin/tar" <<'END'
#!/bin/sh
while [ "$1" != -C ]; do shift; done
mkdir -p "$2/boost_1_92_0/boost" && : > "$2/boost_1_92_0/boost/version.hpp"
exit 2
END
printf '#!/bin/sh\nexit 1\n' > "$T/bin/git"
chmod +x "$T/bin/"*
: > "$T/tmp/boost_1_92_0.tar.bz2"

build() { # make arguments
  PATH=$T/bin:$PATH make -s --no-print-directory -C "$B/src/loader" DYNARMIC=1 TMP="$T/tmp" OUT="$T/out" "$@" 2>&1
}

# has_dynarmic <make arguments>: prints DYNARMIC, which is 0 or 1.
has_dynarmic() {
  printf 'print:\n\t@echo dynarmic $(DYNARMIC)\n' |
    make -s --no-print-directory -C "$B/src/loader" -f Makefile -f - TMP="$T/tmp" OUT="$T/out" "$@" print 2>&1 |
    sed -n 's/^dynarmic //p'
}
check() { # expected value, make arguments
  local want=$1 got; shift
  got=$(has_dynarmic "$@")
  [ "$got" = "$want" ] || { echo "FAIL default $*: DYNARMIC=$got, expected $want"; fail=1; }
}
check 1
check 0 DYNARMIC=0
check 0 STATIC=1
check 0 HOST_OS=Darwin
check 0 "CXX=${CXX:-clang++} -m32"
for value in STATIC=1 "CXX=${CXX:-clang++} -m32"; do
  case $(build DYNARMIC=1 "$value" -n) in
    *"DYNARMIC=1 needs an x86_64 Linux host"*) ;;
    *) echo "FAIL DYNARMIC=1 $value: accepted"; fail=1;;
  esac
done

version=$T/tmp/boost_1_92_0/boost/version.hpp
out=$(build "$version") && { echo "FAIL boost: an interrupted extraction succeeds"; fail=1; }
[ ! -e "$version" ] || { echo "FAIL boost: an interrupted extraction leaves version.hpp: $out"; fail=1; }

# The next run unpacks over what the interrupted one has left, and leaves only the headers.
printf '#!/bin/sh\nwhile [ "$1" != -C ]; do shift; done\nmkdir -p "$2/boost_1_92_0/boost" && : > "$2/boost_1_92_0/boost/version.hpp"\n' \
  > "$T/bin/tar"
out=$(build "$version") && [ -e "$version" ] || { echo "FAIL boost: a second extraction fails: $out"; fail=1; }
[ "$(ls "$T/tmp")" = boost_1_92_0 ] || { echo "FAIL boost: left over: $(ls "$T/tmp")"; fail=1; }

for value in '0123abcd word' '0123abcd;true' 0123ab; do
  out=$(build DYNARMIC_COMMIT="$value" "$T/tmp/dynarmic-build/built")
  case $out in
    *"DYNARMIC_COMMIT=$value is not a commit hash"*) ;;
    *) echo "FAIL DYNARMIC_COMMIT=$value: $out"; fail=1;;
  esac
done
# Without DYNARMIC_COMMIT the pinned commit is fetched, and a failure names DYNARMIC=0.
pinned=$(sed -n 's/^pinned=\([0-9a-f]\{40\}\)$/\1/p' "$B/src/loader/cpu/dynarmic/build.sh")
printf '#!/bin/sh\necho "$@" >> "%s"\n[ "$1" = init ]\n' "$T/git.log" > "$T/bin/git"
out=$(build "$T/tmp/dynarmic-build/built") && { echo "FAIL pinned: succeeds without its source"; fail=1; }
case $out in
  *"cannot fetch dynarmic $pinned"*"make DYNARMIC=0"*) ;;
  *) echo "FAIL pinned: $out"; fail=1;;
esac
! grep -q ls-remote "$T/git.log" || { echo "FAIL pinned: asks for a newer commit"; fail=1; }

echo "build-rules: done, $fail failed"
exit $fail
