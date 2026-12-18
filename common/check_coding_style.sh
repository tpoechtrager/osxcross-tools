#!/usr/bin/env bash
#
# Checks the sources (plist/, platform/, tools/, util/) and the tests (tests/)
# against the CODING_STYLE.md of the tools:
#
#   - names and parameter comments such as /*strict=*/ (clang-tidy, rules
#     in .clang-tidy)
#   - lines longer than 80 columns
#   - tabs and trailing whitespace
#   - "*" without a space in front of it (Image*, char**)
#   - license header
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
done < <(find plist platform tools util -name '*.cpp' | LC_ALL=C sort)

while IFS= read -r f; do
  FILES+=("$f")
done < <(find plist platform tools util -name '*.cpp' -o -name '*.h' |
         LC_ALL=C sort)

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

FLAGS=(-std=c++11 -I..)
TEST_FLAGS=("${FLAGS[@]}" -Itests -DUT_SOURCE_DIR='"x"' -DUT_DATA_DIR='"x"')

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

exit $status
