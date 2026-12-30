#!/usr/bin/env bash
#
# Checks the sources (src/), the tests (tests/) and the fuzz target (fuzz/)
# against ../CODING_STYLE.md:
#
#   - names and parameter comments such as /*strict=*/ (clang-tidy, rules
#     in src/.clang-tidy)
#   - lines longer than 80 columns
#   - tabs and trailing whitespace
#   - "*" without a space in front of it (Image*, char**)
#   - license header
#   - the layers of src/: each directory includes only the ones below it
#   - .cpp files of more than 600 lines, except the generated class rules
#
# Prints the violations and exits with 1 if there are any; prints nothing
# and exits with 0 otherwise.
#
# Usage: ./check_coding_style.sh
#        CLANG_TIDY=/path/to/clang-tidy ./check_coding_style.sh
#

cd "$(dirname "$0")" || exit 1

CLANG_TIDY=${CLANG_TIDY:-clang-tidy}
SOURCES=()
FILES=()
TEST_SOURCES=()
TEST_FILES=()

while IFS= read -r f; do
  SOURCES+=("$f")
done < <(find src -name '*.cpp' | LC_ALL=C sort)

while IFS= read -r f; do
  FILES+=("$f")
done < <(find src -name '*.cpp' -o -name '*.h' | LC_ALL=C sort)

while IFS= read -r f; do
  TEST_SOURCES+=("$f")
done < <(find tests fuzz -name obj -prune -o -name '*.cpp' -print |
         LC_ALL=C sort)

while IFS= read -r f; do
  TEST_FILES+=("$f")
done < <(find tests fuzz -name obj -prune -o \( -name '*.cpp' -o \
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

# The flags that the Makefiles pass; their values do not matter here.
FLAGS=(-std=c++11 -Isrc -I. -I..)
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

# Layers, see README.md: which directories of src/ each one may include.
checkLayer() {
  local dir=$1 allowed=$2
  report "src/$dir may only include $allowed" \
    "$(grep -n -E '^#include "(appkit|document|nib|output|program|shared|storyboard|target|uikit)/' \
         src/"$dir"/*.cpp src/"$dir"/*.h |
       grep -v -E "\"($allowed)/")"
}

checkLayer document "document"
checkLayer target "target"
checkLayer nib "nib|document|target"
checkLayer storyboard "storyboard|nib|document|target"
checkLayer shared "shared|nib|document|target"
checkLayer appkit "appkit|shared|storyboard|nib|document|target"
checkLayer uikit "uikit|shared|storyboard|nib|document|target"
checkLayer output "output|nib|document|target"

report "files of more than 600 lines" \
  "$(find src -name '*.cpp' ! -name 'class-rules-*' -exec awk \
     'END { if (NR > 600) print FILENAME ": " NR }' {} \;)"

exit $status
