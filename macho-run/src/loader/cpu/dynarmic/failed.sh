#!/bin/sh
# Says after a failed build what to do: failed.sh <build directory> <commit>. <build directory>/worked holds the last
# commit with which the loader was linked.
last=$(cat "$1/worked" 2>/dev/null)
echo "macho-run: the build with dynarmic $(printf '%.8s' "$2") failed." >&2

if [ -n "$last" ] && [ "$last" != "$2" ]; then
  echo "macho-run: the last commit that worked: make DYNARMIC=1 DYNARMIC_COMMIT=$last" >&2
else
  echo "macho-run: DYNARMIC_COMMIT=<hash> selects another commit of dynarmic." >&2
fi
