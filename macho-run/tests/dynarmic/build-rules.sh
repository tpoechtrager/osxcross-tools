#!/usr/bin/env bash
# Tests of the rules of src/loader/Makefile that fetch for dynarmic: an interrupted extraction of Boost leaves no
# directory that looks complete, and a DYNARMIC_COMMIT that is not one hash is refused. Programs in PATH stand in for
# those of the network and the archive, nothing is fetched or built. Run: tests/dynarmic/build-rules.sh (x86_64 Linux)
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
echo "build-rules: done, $fail failed"
exit $fail
