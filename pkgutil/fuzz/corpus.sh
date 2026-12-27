#!/usr/bin/env bash
#
# corpus.sh <obj> <pkgutil-root>: writes the start corpus of the targets to
# <obj>/corpus/<target>/. Those of the target bom are the Boms of
# the packages (if pkgutil is built). Those of the target flatten are a few trees (see
# fuzz-flatten.cpp). Those of the target tool are the installer packages of
# common/fuzz/pkg-seeds.sh (unsigned, and signed with the test PKI and the
# test build of productsign), each with every command byte of fuzz-tool.cpp
# in front. Called by "make corpus".

set -eu

obj=$1
root=$2
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work" "$out"
mkdir -p "$work" "$out/tool" "$out/flatten" "$out/bom"

# Trees: files, directories, symbolic and hard links, modes and times.
printf '\0\0\1a\5hello\1\3sub\0\1b\0\2\3\4link\1a' \
  > "$out/flatten/tree"
printf '\0\0\1a\3abc\4\1h\0\5\11\355\6\377\0\0\0' \
  > "$out/flatten/hard-link"
printf '\1\0\1a\1x' > "$out/flatten/inside"
printf '\2\3\3esc\14../secret\3\3abs\4/etc' > "$out/flatten/links-out"
printf '\0\200\1b\3xyz\1\1d\1\1e\0\3a<&\2">' > "$out/flatten/big"
printf '\0\0\2 \t\1\n\3\2\r\n\3 a ' > "$out/flatten/white-space"
printf '\0\201\1d\72\0\1f\1x' > "$out/flatten/deepest"
printf '\0\201\1d\73\0\1f\1x' > "$out/flatten/too-deep"
printf '\0\0\2\303\251\1x\0\1\377\1x' > "$out/flatten/not-utf8"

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

# Boms: those of the packages.
for pkg in "$work"/pkgs/*.pkg; do
  base=$(basename "$pkg" .pkg)
  rm -rf "$work/x"
  if "$root/pkgutil" --expand "$pkg" "$work/x" > /dev/null 2>&1; then
    find "$work/x" -name Bom | while read -r bom; do
      cp "$bom" "$out/bom/$base-$(echo "$bom" | cksum | cut -d' ' -f1)"
    done
  fi
done

echo "  bom: $(ls "$out/bom" | wc -l) files"
echo "  tool: $(ls "$out/tool" | wc -l) files"
echo "  flatten: $(ls "$out/flatten" | wc -l) files"
