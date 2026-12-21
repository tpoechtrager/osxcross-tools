#!/usr/bin/env bash
#
# corpus.sh <obj> <pkgutil-root>: writes the start corpus of the target tool
# to <obj>/corpus/tool/. The files are the installer packages of
# common/fuzz/pkg-seeds.sh (unsigned, and signed with the test PKI and the
# test build of productsign), each with every command byte of fuzz-tool.cpp
# in front. Called by "make corpus".

set -eu

obj=$1
root=$2
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work" "$out"
mkdir -p "$work" "$out/tool"

"$root/../common/fuzz/pkg-seeds.sh" "$work/pkgs" "$work/src" > /dev/null 2>&1

for pkg in "$work"/pkgs/*.pkg; do
  base=$(basename "$pkg" .pkg)
  for command in 0 1 2 3 4 5 6 7; do
    {
      printf "\\$(printf '%03o' "$command")"
      cat "$pkg"
    } > "$out/tool/$base-$command"
  done
done

echo "  tool: $(ls "$out/tool" | wc -l) files"
