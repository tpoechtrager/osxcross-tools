#!/usr/bin/env bash
#
# Checks the sources (src/) and the tests (tests/) against ../codesign/
# CODING_STYLE.md and the layer rule of src/compress, src/archive and src/image:
#
#   - names and parameter comments such as /*strict=*/ (clang-tidy, rules
#     in src/.clang-tidy)
#   - lines longer than 80 columns
#   - tabs and trailing whitespace
#   - "*" without a space in front of it (Image*, char**)
#   - license header
#   - the format layers include only common/, each other and the standard
#     library
#
# Prints the violations and exits with 1 if there are any; prints nothing
# and exits with 0 otherwise.
#
# Usage: ./check_coding_style.sh
#        CLANG_TIDY=/opt/llvm/21.1.0/bin/clang-tidy ./check_coding_style.sh
#

cd "$(dirname "$0")" || exit 1

CLANG_TIDY=${CLANG_TIDY:-clang-tidy}
SOURCES=()
FILES=()
TEST_SOURCES=()
TEST_FILES=()

while IFS= read -r f; do
  SOURCES+=("$f")
done < <(find src third_party -name '*.cpp' | LC_ALL=C sort)

while IFS= read -r f; do
  FILES+=("$f")
done < <(find src third_party -name '*.cpp' -o -name '*.h' | LC_ALL=C sort)

while IFS= read -r f; do
  TEST_SOURCES+=("$f")
done < <(find tests -path tests/obj -prune -o -name '*.cpp' -print |
         LC_ALL=C sort)

while IFS= read -r f; do
  TEST_FILES+=("$f")
done < <(find tests -path tests/obj -prune -o \( -name '*.cpp' -o \
         -name '*.h' \) -print | LC_ALL=C sort)

status=0

# report <message> <grep/awk output>: print the lines and fail if there are any
report() {
  if [ -n "$2" ]; then
    echo "$1:"
    echo "$2" | sed 's/^/  /'
    status=1
  fi
}

# The header of liblzma, which src/compress/xz.cpp includes.
XZ_API=obj/xz-src/src/liblzma/api
if [ ! -f "$XZ_API/lzma.h" ]; then
  sh third_party/fetch.sh xz third_party/xz/download obj/xz-src 1>&2 ||
    status=1
fi

# The header of libdeflate, which src/compress/gzip.cpp and zlib.cpp include.
LD_DIR=obj/libdeflate-src
if [ ! -f "$LD_DIR/libdeflate.h" ]; then
  sh third_party/fetch.sh libdeflate third_party/libdeflate/download \
    "$LD_DIR" 1>&2 || status=1
fi

# The header of libbz2, which src/image/udif.cpp includes.
BZ_DIR=obj/bzip2-src
if [ ! -f "$BZ_DIR/bzlib.h" ]; then
  sh third_party/fetch.sh bzip2 third_party/bzip2/download \
    "$BZ_DIR" 1>&2 || status=1
fi

# The flags that the Makefiles pass; their values do not matter here.
FLAGS=(-std=c++11 -Isrc -I. -I.. -I"$XZ_API" -I"$LD_DIR" -I"$BZ_DIR")
TEST_FLAGS=("${FLAGS[@]}" -Itests -I.. -DUT_SOURCE_DIR='"x"' -DUT_DATA_DIR='"x"')

# Names and parameter comments. The headers are checked through the sources
# that include them.
if command -v "$CLANG_TIDY" &>/dev/null; then
  for f in "${SOURCES[@]}"; do
    "$CLANG_TIDY" --quiet --warnings-as-errors='*' \
      --config-file=src/.clang-tidy "$PWD/$f" -- "${FLAGS[@]}" 2>/dev/null ||
      status=1
  done

  for f in "${TEST_SOURCES[@]}"; do
    "$CLANG_TIDY" --quiet --warnings-as-errors='*' \
      --config-file=src/.clang-tidy "$PWD/$f" -- "${TEST_FLAGS[@]}" \
      2>/dev/null || status=1
  done
else
  echo "$CLANG_TIDY not found; set CLANG_TIDY to its path" 1>&2
  status=1
fi

FILES+=("${TEST_FILES[@]}")

# Formatting
report "lines longer than 80 columns" \
  "$(awk 'length($0) > 80 { print FILENAME ":" FNR ": " length($0) }' \
     "${FILES[@]}")"

report "tabs" \
  "$(grep -n -F "$(printf '\t')" "${FILES[@]}")"

report "trailing whitespace" \
  "$(grep -n -E ' +$' "${FILES[@]}")"

report "\"*\" without a space in front of it" \
  "$(grep -n -E '[A-Za-z_>]\*+([,)=]| [A-Za-z_])' "${FILES[@]}" |
     grep -v -E '^[^:]+:[0-9]+:[[:space:]]*(//|/\*|\*)' |
     grep -v -E '"[^"]*[A-Za-z_>]\*+([,)=]| [A-Za-z_])[^"]*"')"

# License header
missing=""
for f in "${FILES[@]}"; do
  if ! head -20 "$f" | grep -q "SPDX-License-Identifier: GPL-2.0-only"; then
    missing+="$f"$'\n'
  fi
done
report "files without a license header" "${missing%$'\n'}"

# Layers: the code in src/compress, src/archive and src/image (and their tests)
# includes only common/, the standard library and the layers below it:
# compress uses nothing of the tool, archive may use compress, image may use
# both. Only src/compress/xz.cpp includes lzma.h, only src/compress/gzip.cpp
# and zlib.cpp include libdeflate.h, and only src/image/udif.cpp includes
# bzlib.h.
layerViolations=""
check_layer() {
  local dir=$1 allowed=$2 file
  [ -d "$dir" ] || return 0
  while IFS= read -r file; do
    out=$(grep -n -E '^[[:space:]]*#[[:space:]]*include[[:space:]]*"' "$file" |
          grep -v -E "\"($allowed)/") || true
    [ -n "$out" ] && layerViolations+=$(echo "$out" | sed "s|^|$file:|")$'\n'
  done < <(find "$dir" \( -name '*.cpp' -o -name '*.h' \) | LC_ALL=C sort)
}

check_layer src/compress 'common|compress'
check_layer src/archive 'common|compress|archive'
check_layer src/image 'common|compress|archive|image'
check_layer tests/compress 'common|compress|harness|test-framework'
check_layer tests/archive 'common|compress|archive|harness|test-framework'
check_layer tests/image \
  'common|compress|archive|image|harness|test-framework'
report "includes that break the layers (see README.md)" \
  "${layerViolations%$'\n'}"

lzmaUsers=$(grep -l -E '#[[:space:]]*include[[:space:]]*[<"]lzma\.h[>"]' \
              $(find src tests fuzz 2>/dev/null -path '*/obj' -prune -o \
                \( -name '*.cpp' -o -name '*.h' \) -print \
                | LC_ALL=C sort) | grep -v '^src/compress/xz\.cpp$') || true
report "files other than src/compress/xz.cpp that include lzma.h" \
  "$lzmaUsers"

deflateUsers=$(grep -l -E \
                 '#[[:space:]]*include[[:space:]]*[<"]libdeflate\.h[>"]' \
                 $(find src tests fuzz 2>/dev/null -path '*/obj' -prune -o \
                   \( -name '*.cpp' -o -name '*.h' \) -print \
                   | LC_ALL=C sort) |
               grep -v -E '^src/compress/(gzip|zlib)\.cpp$') || true
report "files other than src/compress/gzip.cpp and zlib.cpp that include libdeflate.h" \
  "$deflateUsers"

bzipUsers=$(grep -l -E '#[[:space:]]*include[[:space:]]*[<"]bzlib\.h[>"]' \
              $(find src tests fuzz 2>/dev/null -path '*/obj' -prune -o \
                \( -name '*.cpp' -o -name '*.h' \) -print \
                | LC_ALL=C sort) | grep -v '^src/image/udif\.cpp$') || true
report "files other than src/image/udif.cpp that include bzlib.h" \
  "$bzipUsers"

exit $status
