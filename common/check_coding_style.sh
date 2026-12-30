#!/usr/bin/env bash
#
# Checks the sources (the directories in SOURCE_DIRS), the tests (tests/) and
# the fuzz targets (fuzz/) against ../CODING_STYLE.md. The files
# are found independently of these lists: a .cpp or .h file below this
# directory (except in obj*/) that none of them covers is an error, and so is
# a listed directory that does not exist.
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
#        CLANG_TIDY=/path/to/clang-tidy ./check_coding_style.sh
#

cd "$(dirname "$0")" || exit 1

CLANG_TIDY=${CLANG_TIDY:-clang-tidy}
# The directories with the project's sources, one rule each. tests/ and fuzz/
# are the other two rules.
SOURCE_DIRS=(base codesign crypto formats pch tls tools)
RULE_DIRS=("${SOURCE_DIRS[@]}" tests fuzz)

status=0

# All files of the project: the .cpp and .h files below this directory, except
# the build directories obj*/ (they have the downloaded sources and the
# generated files).
ALL=()

while IFS= read -r f; do
  ALL+=("$f")
done < <(find . -type d -name 'obj*' -prune -o \
         \( -name '*.cpp' -o -name '*.h' \) -print | sed 's|^\./||' |
         LC_ALL=C sort)

SOURCES=()
FILES=()
TEST_SOURCES=()
TEST_FILES=()
FUZZ_FILES=()
uncovered=""

for dir in "${RULE_DIRS[@]}"; do
  if [ ! -d "$dir" ]; then
    echo "the rule for the directory $dir has no directory" 1>&2
    status=1
  fi
done

for f in "${ALL[@]}"; do
  covered=0

  for dir in "${SOURCE_DIRS[@]}"; do
    case "$f" in
    "$dir"/*)
      FILES+=("$f")
      [ "${f%.cpp}" != "$f" ] && SOURCES+=("$f")
      covered=1
      ;;
    esac
  done

  case "$f" in
  tests/*)
    TEST_FILES+=("$f")
    [ "${f%.cpp}" != "$f" ] && TEST_SOURCES+=("$f")
    covered=1
    ;;
  fuzz/*)
    FUZZ_FILES+=("$f")
    covered=1
    ;;
  esac

  [ $covered = 1 ] || uncovered+="$f"$'\n'
done

# report <message> <grep/awk output>: print the lines and fail if there are any
report() {
  if [ -n "$2" ]; then
    echo "$1:"
    echo "$2" | sed 's/^/  /'
    status=1
  fi
}

report "files that no rule covers (add the directory to RULE_DIRS)" \
  "${uncovered%$'\n'}"

# The headers of liblzma, libdeflate and libbz2, which compress/xz.cpp,
# gzip.cpp, gzip-reference.cpp, zlib.cpp and bzip2.cpp include.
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

# The headers of Mbed TLS, for tls/mbedtls/.
MB_DIR=obj/mbedtls-src
if [ ! -f "$MB_DIR/include/mbedtls/ssl.h" ]; then
  sh formats/third_party/fetch.sh mbedtls \
    formats/third_party/mbedtls/download "$MB_DIR" 1>&2 || status=1
fi

# The certificates of formats/archive/apple-roots.cpp and
# crypto/identity/apple-certificates.cpp.
if [ ! -f obj/apple-roots/apple-roots.inc ] ||
   [ ! -f obj/apple-roots/apple-intermediates.inc ]; then
  sh formats/third_party/apple-roots/make-tables.sh \
    formats/third_party/apple-roots obj/apple-roots 1>&2 || status=1
fi

# The table of formats/archive/known-archives.cpp. The script writes the file
# only if it changes.
sh formats/known-archives/make-table.sh formats/known-archives/manifest.tsv \
  obj/known-archives 1>&2 || status=1

# The flags that the Makefiles pass; their values do not matter here.
FLAGS=(-std=c++11 -I.. -I"$XZ_API" -I"$LD_DIR" -I"$BZ_DIR" -Iobj
       -DOSXCROSS_TOOLS_CRYPTO_OPENSSL=1 -DOSXCROSS_TOOLS_CRYPTO_BUILTIN=1
       -DOSXCROSS_TOOLS_DEFAULT_CRYPTO='"openssl"'
       -isystem "$MB_DIR/include" -isystem "$MB_DIR/tf-psa-crypto/include"
       -isystem "$MB_DIR/tf-psa-crypto/drivers/builtin/include"
       -DOSXCROSS_TOOLS_TLS_OPENSSL=1 -DOSXCROSS_TOOLS_TLS_MBEDTLS=1
       -DOSXCROSS_TOOLS_TLS_REASON='"x"')
TEST_FLAGS=("${FLAGS[@]}" -DUT_COMMON_DIR='"x"' -DUT_SOURCE_DIR='"x"' -DUT_DATA_DIR='"x"')

# Names and parameter comments. The headers are checked through the sources
# that include them.
if command -v "$CLANG_TIDY" &>/dev/null; then
  # The files of base/platform/win32/ need the headers of MinGW-w64, which the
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
    base/platform/win32/*)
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

  # The value of a variable of fuzz/Makefile, with its continuation lines.
  fuzzTargets() {
    sed -e ':a' -e '/\\$/N' -e 's/\\\n[[:space:]]*//' -e 'ta' fuzz/Makefile |
      sed -n "s/^$1 = //p"
  }

  if [ -z "$(fuzzTargets TARGETS)" ]; then
    echo "fuzz/Makefile has no TARGETS" 1>&2
    status=1
  fi

  # fuzz.cpp is one source that the Makefile compiles once for each target
  # of TARGETS, each with its own macro; the OWN_TARGETS have a file of their
  # own.
  for t in $(fuzzTargets TARGETS); do
    "$CLANG_TIDY" --quiet --warnings-as-errors='*' \
      --config-file=.clang-tidy "$PWD/fuzz/fuzz.cpp" -- "${FLAGS[@]}" \
      "-DFUZZ_TARGET_$(printf %s "$t" | tr a-z A-Z)" 2>/dev/null || status=1
  done

  for t in $(fuzzTargets OWN_TARGETS); do
    "$CLANG_TIDY" --quiet --warnings-as-errors='*' \
      --config-file=.clang-tidy "$PWD/fuzz/fuzz-$t.cpp" -- "${FLAGS[@]}" \
      2>/dev/null || status=1
  done
else
  echo "$CLANG_TIDY not found; set CLANG_TIDY to its path" 1>&2
  status=1
fi

FILES+=("${TEST_FILES[@]}" "${FUZZ_FILES[@]}")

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
  if ! head -20 "$f" | grep -qE "SPDX-License-Identifier: (GPL-2.0-only|MIT)"; then
    missing+="$f"$'\n'
  fi
done
report "files without a license header" "${missing%$'\n'}"

# Layers: each directory includes only itself and the ones below it (the
# paths are those of the includes, as in "common/formats/archive/xar.h").
# The code of base/ is the base layer. macho/, hmap/ and udif/ include only
# themselves and the rest of the base; the other directories of the base do
# not include them. crypto/ includes only itself
# and the base. codesign/ includes itself, crypto/ and the base. In it, blob/
# includes only itself and the base, requirements/ also blob/, signature/
# both, dmg/ and verify/ all three (verify/ also dmg/ and ticket/), bundle/
# all four, distribution/ all five. ticket/ stands alone. tls/ includes only
# itself and the base.
# formats/ may include crypto/, and in it compress uses nothing of the other
# directories, archive may use compress, image both, package compress and
# archive, and diskimage compress, archive and image. The tests of a
# directory follow the rule of the directory and may also include the harness
# and the test framework.
# Only compress/xz.cpp includes lzma.h, only compress/gzip.cpp,
# gzip-reference.cpp and zlib.cpp include libdeflate.h, only compress/bzip2.cpp includes
# bzlib.h, and only compress/lzfse.cpp includes lzfse.h. Only crypto/openssl/
# and tls/openssl/ include the headers of OpenSSL, and only tls/mbedtls/ those
# of Mbed TLS.
layerViolations=""
LAYER_DIRS=()
check_layer() {
  local dir=$1 allowed=$2 file out
  LAYER_DIRS+=("$dir")

  if [ ! -d "$dir" ]; then
    layerViolations+="$dir: the rule has no directory"$'\n'
    return 0
  fi

  while IFS= read -r file; do
    out=$(grep -n -E '^[[:space:]]*#[[:space:]]*include[[:space:]]*"' "$file" |
          grep -v -E "\"($allowed)/") || true
    [ -n "$out" ] && layerViolations+=$(echo "$out" | sed "s|^|$file:|")$'\n'
  done < <(find "$dir" \( -name '*.cpp' -o -name '*.h' \) | LC_ALL=C sort)
}

BASE_LOW='common/base/(plist|util|platform|http|json|xml)'
BASE='common/base/(plist|util|platform|http|json|xml|macho|hmap|udif)'
CRYPTO='common/crypto'
check_layer crypto "$BASE|$CRYPTO|apple-roots"
check_layer tls 'common/base/(util|platform|http)|common/tls'
check_layer codesign/blob "$BASE|common/codesign/blob"
check_layer codesign/requirements \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements)"
check_layer codesign/signature \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature)"
check_layer codesign/dmg \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature|dmg)"
check_layer codesign/verify \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature|dmg|ticket|verify)"
check_layer codesign/bundle \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature|verify|bundle)"
check_layer codesign/distribution \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature|verify|bundle|distribution)"
check_layer codesign/profile "$BASE|$CRYPTO|common/codesign/profile"
check_layer codesign/ticket "$BASE|$CRYPTO|common/codesign/ticket"
check_layer formats/compress "$BASE|$CRYPTO|common/formats/compress"
# apple-roots/apple-roots.inc is made by apple-roots/make-tables.sh,
# known-archives/known-archives.inc by known-archives/make-table.sh.
check_layer formats/archive \
  "$BASE|$CRYPTO|common/formats/(compress|archive)|apple-roots|known-archives"
check_layer formats/image \
  "$BASE|$CRYPTO|common/formats/(compress|archive|image)"
check_layer formats/diskimage \
  "$BASE|$CRYPTO|common/formats/(compress|archive|image|diskimage)"
check_layer formats/package \
  "$BASE|$CRYPTO|common/formats/(compress|archive|package)"
check_layer formats/resources "$BASE|common/formats/resources"
check_layer formats/extract \
  "$BASE|$CRYPTO|common/formats/(compress|archive|extract)"
check_layer base/macho "$BASE_LOW|common/base/macho"
check_layer base/hmap "$BASE_LOW|common/base/hmap"
check_layer base/udif "$BASE_LOW|common/base/udif"
for dir in plist util platform http json; do
  check_layer "base/$dir" "$BASE_LOW"
done
check_layer base/xml 'common/base/(util|xml)'
check_layer tools "$BASE|$CRYPTO"
# The precompiled header has standard headers only.
check_layer pch common/pch

TESTS='common/tests/harness|test-framework'
for dir in plist util platform http json xml; do
  check_layer "tests/base/$dir" "$BASE_LOW|$TESTS"
done
check_layer tests/crypto "$BASE|$CRYPTO|$TESTS|common/tests/crypto"
check_layer tests/tls "$BASE_LOW|$CRYPTO|common/tls|$TESTS"
check_layer tests/formats/compress \
  "$BASE|$CRYPTO|common/formats/compress|$TESTS"
check_layer tests/formats/archive \
  "$BASE|$CRYPTO|common/formats/(compress|archive)|$TESTS"
check_layer tests/codesign/blob "$BASE|$CRYPTO|common/codesign/blob|$TESTS"
check_layer tests/codesign/dmg \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature|dmg)|$TESTS"
check_layer tests/codesign/requirements \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements)|$TESTS"
check_layer tests/codesign/signature \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature)|$TESTS"
check_layer tests/codesign/distribution "$BASE|$CRYPTO|common/codesign|$TESTS"
check_layer tests/codesign/profile \
  "$BASE|$CRYPTO|common/codesign/profile|$TESTS"
check_layer tests/codesign/ticket "$BASE|$CRYPTO|common/codesign/ticket|$TESTS"
check_layer tests/codesign/verify \
  "$BASE|$CRYPTO|common/codesign/(blob|requirements|signature|verify)|$TESTS"
check_layer tests/formats/diskimage \
  "$BASE|$CRYPTO|common/formats/(compress|archive|image|diskimage)|$TESTS"
check_layer tests/formats/package \
  "$BASE|$CRYPTO|common/formats/(compress|archive|package)|$TESTS"
check_layer tests/formats/resources \
  "$BASE|common/formats/resources|$TESTS"
check_layer tests/formats/extract \
  "$BASE|$CRYPTO|common/formats/(compress|archive|extract)|$TESTS"
check_layer tests/base/macho "$BASE|$TESTS"
check_layer tests/base/hmap "$BASE|$TESTS"
check_layer tests/base/udif "$BASE|$TESTS"
check_layer tests/formats/image \
  "$BASE|$CRYPTO|common/formats/(compress|archive|image)|$TESTS"

# Every file is under a directory with a layer rule, except the harness of the
# tests (it uses what the tests need), the fuzz targets (they use every
# layer) and the probes of the third-party libraries.
unlayered=""
for f in "${ALL[@]}"; do
  case "$f" in
  tests/harness/* | fuzz/* | formats/third_party/*) continue ;;
  esac

  covered=0

  for dir in "${LAYER_DIRS[@]}"; do
    case "$f" in "$dir"/*) covered=1 ;; esac
  done

  [ $covered = 1 ] || unlayered+="$f"$'\n'
done
layerViolations+=${unlayered:+"$(echo "${unlayered%$'\n'}" |
  sed 's|$|: no layer rule covers the file|')"$'\n'}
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
check_wrapper libdeflate.h 'formats/compress/(gzip|gzip-reference|zlib)\.cpp'
check_wrapper bzlib.h 'formats/compress/bzip2\.cpp'
check_wrapper lzfse.h 'formats/compress/lzfse\.cpp'
check_wrapper 'openssl/[a-z0-9_]+\.h' '(crypto|tls)/openssl/[a-z]+\.(cpp|h)|tests/(harness|crypto)/[a-z-]+\.(cpp|h)'
check_wrapper '(mbedtls|psa)/[a-z0-9_]+\.h' 'tls/mbedtls/[a-z]+\.(cpp|h)'

exit $status
