#!/usr/bin/env bash
#
# Checks the sources (codesign/, crypto/, formats/, hmap/, http/, json/,
# macho/, plist/, platform/, tools/, udif/, util/) and the tests (tests/)
# against the CODING_STYLE.md of the tools:
#
#   - names and parameter comments such as /*strict=*/ (clang-tidy, rules
#     in .clang-tidy)
#   - lines longer than 80 columns
#   - tabs and trailing whitespace
#   - "*" without a space in front of it (Image*, char**)
#   - license header
#   - the layers: the code of one directory includes only the layers below it
#     (see README.md), and the external libraries only through the files that
#     wrap them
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
done < <(find codesign crypto formats hmap http json macho plist platform tools \
         udif util -name '*.cpp' | LC_ALL=C sort)

while IFS= read -r f; do
  FILES+=("$f")
done < <(find codesign crypto formats hmap http json macho plist platform tools \
         udif util \( -name '*.cpp' -o -name '*.h' \) | LC_ALL=C sort)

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

# The headers of liblzma, libdeflate and libbz2, which compress/xz.cpp,
# gzip.cpp, zlib.cpp and image/udif.cpp include.
XZ_API=obj/xz-src/src/liblzma/api
if [ ! -f "$XZ_API/lzma.h" ]; then
  sh formats/third_party/fetch.sh xz formats/third_party/xz/download \
    obj/xz-src 1>&2 || status=1
fi

LD_DIR=obj/libdeflate-src
if [ ! -f "$LD_DIR/libdeflate.h" ]; then
  sh formats/third_party/fetch.sh libdeflate \
    formats/third_party/libdeflate/download "$LD_DIR" 1>&2 || status=1
fi

BZ_DIR=obj/bzip2-src
if [ ! -f "$BZ_DIR/bzlib.h" ]; then
  sh formats/third_party/fetch.sh bzip2 formats/third_party/bzip2/download \
    "$BZ_DIR" 1>&2 || status=1
fi

# The flags that the Makefiles pass; their values do not matter here.
# The defines that the Makefiles pass for the crypto backends; their values do
# not matter here.
FLAGS=(-std=c++11 -I.. -I"$XZ_API" -I"$LD_DIR" -I"$BZ_DIR"
       -DOSXCROSS_TOOLS_CRYPTO_OPENSSL=1 -DOSXCROSS_TOOLS_CRYPTO_BUILTIN=1
       -DOSXCROSS_TOOLS_DEFAULT_CRYPTO='"openssl"')
TEST_FLAGS=("${FLAGS[@]}" -DUT_COMMON_DIR='"x"' -DUT_SOURCE_DIR='"x"' -DUT_DATA_DIR='"x"')

# Names and parameter comments. The headers are checked through the sources
# that include them.
if command -v "$CLANG_TIDY" &>/dev/null; then
  # The files of platform/win32/ need the headers of MinGW-w64, which the
  # compiler x86_64-w64-mingw32-g++ knows (without its own headers of
  # intrinsics, which clang cannot read).
  WIN32_FLAGS=("${FLAGS[@]}" --target=x86_64-w64-mingw32)
  MINGW=${MINGW_CXX:-x86_64-w64-mingw32-g++}

  if command -v "$MINGW" &>/dev/null; then
    while IFS= read -r dir; do
      WIN32_FLAGS+=(-isystem "$dir")
    done < <("$MINGW" -x c++ -E -v - < /dev/null 2>&1 |
             sed -n '/^#include <...> search starts here:/,/^End of search/p' |
             grep '^ /' | sed 's/^ //' |
             grep -v '/gcc/[^/]*/[^/]*/include\(-fixed\)\?$')
  fi

  for f in "${SOURCES[@]}"; do
    case "$f" in
    platform/win32/*)
      if ! command -v "$MINGW" &>/dev/null; then
        echo "$MINGW not found; $f is not checked" 1>&2
        continue
      fi

      flags=("${WIN32_FLAGS[@]}")
      ;;
    *)
      flags=("${FLAGS[@]}")
      ;;
    esac

    "$CLANG_TIDY" --quiet --warnings-as-errors='*' \
      --config-file=.clang-tidy "$PWD/$f" -- "${flags[@]}" 2>/dev/null ||
      status=1
  done

  for f in "${TEST_SOURCES[@]}"; do
    "$CLANG_TIDY" --quiet --warnings-as-errors='*' \
      --config-file=.clang-tidy "$PWD/$f" -- "${TEST_FLAGS[@]}" \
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

# Layers: each directory includes only itself and the ones below it (the
# paths are those of the includes, as in "common/formats/archive/xar.h").
# The code of common/ without crypto/ and formats/ is the base layer. macho/,
# hmap/ and udif/ include only themselves and the rest of the base; the other
# directories of the base do not include them. crypto/ includes only itself
# and the base. codesign/ includes itself, crypto/ and the base. In it, blob/
# includes only itself and the base, requirements/ also blob/, and signature/
# both.
# formats/ may include crypto/, and in it compress uses nothing of the other
# directories, archive may use compress, and image both. The tests may also include the harness and the test framework.
# Only compress/xz.cpp includes lzma.h, only compress/gzip.cpp and zlib.cpp
# include libdeflate.h, only image/udif.cpp includes bzlib.h, and only
# crypto/openssl/ includes the headers of OpenSSL.
layerViolations=""
check_layer() {
  local dir=$1 allowed=$2 file out
  [ -d "$dir" ] || return 0
  while IFS= read -r file; do
    out=$(grep -n -E '^[[:space:]]*#[[:space:]]*include[[:space:]]*"' "$file" |
          grep -v -E "\"($allowed)/") || true
    [ -n "$out" ] && layerViolations+=$(echo "$out" | sed "s|^|$file:|")$'\n'
  done < <(find "$dir" \( -name '*.cpp' -o -name '*.h' \) | LC_ALL=C sort)
}

BASE_LOW='common/(plist|util|platform|http|json)'
BASE='common/(plist|util|platform|http|json|macho|hmap|udif)'
CRYPTO='common/crypto'
check_layer crypto "$BASE|$CRYPTO"
check_layer codesign/blob "$BASE|common/codesign/blob"
check_layer codesign/requirements \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements)"
check_layer codesign/signature \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature)"
check_layer formats/compress "$BASE|$CRYPTO|common/formats/compress"
check_layer formats/archive "$BASE|$CRYPTO|common/formats/(compress|archive)"
check_layer formats/image \
  "$BASE|$CRYPTO|common/formats/(compress|archive|image)"
check_layer macho "$BASE_LOW|common/macho"
check_layer hmap "$BASE_LOW|common/hmap"
check_layer udif "$BASE_LOW|common/udif"
for dir in plist util platform http json; do
  check_layer "$dir" "$BASE_LOW"
done
check_layer tools "$BASE|$CRYPTO"

TESTS='common/tests/harness|test-framework'
check_layer tests/crypto "$BASE|$CRYPTO|$TESTS|common/tests/crypto"
check_layer tests/formats/compress \
  "$BASE|$CRYPTO|common/formats/compress|$TESTS"
check_layer tests/formats/archive \
  "$BASE|$CRYPTO|common/formats/(compress|archive)|$TESTS"
check_layer tests/codesign/blob "$BASE|$CRYPTO|common/codesign/blob|$TESTS"
check_layer tests/codesign/requirements \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements)|$TESTS"
check_layer tests/codesign/signature \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature)|$TESTS"
check_layer tests/macho "$BASE|$TESTS"
check_layer tests/hmap "$BASE|$TESTS"
check_layer tests/udif "$BASE|$TESTS"
check_layer tests/formats/image \
  "$BASE|$CRYPTO|common/formats/(compress|archive|image)|$TESTS"
report "includes that break the layers (see README.md)" \
  "${layerViolations%$'\n'}"

# <header> <the only files that may include it>
check_wrapper() {
  local header=$1 only=$2 users
  users=$(grep -l -E "#[[:space:]]*include[[:space:]]*[<\"]$header[>\"]" \
            $(find . \( -path ./obj -o -path ./fuzz/obj -o \
                    -path ./formats/third_party \) -prune -o \
              \( -name '*.cpp' -o -name '*.h' \) -print |
              LC_ALL=C sort) | grep -v -E "^\./($only)\$") || true
  report "files other than $only that include $header" "$users"
}

check_wrapper lzma.h 'formats/compress/xz\.cpp'
check_wrapper libdeflate.h 'formats/compress/(gzip|zlib)\.cpp'
check_wrapper bzlib.h 'formats/image/udif\.cpp'
check_wrapper 'openssl/[a-z0-9_]+\.h' 'crypto/openssl/[a-z]+\.(cpp|h)|tests/(harness|crypto)/[a-z-]+\.(cpp|h)'

exit $status
