#!/usr/bin/env bash
# Tests tools/source-notices.sh, which tools/release.sh uses for licenses/runtime/source-notices of a package:
# the notice of every source of the runtime is in it, also one behind another comment, except our own. Needs no build.
# Run: tests/source-notices.sh
B=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/source-notices.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fail=0

check() { # DESCRIPTION COMMAND...
  local what=$1
  shift
  if "$@"; then echo "ok   $what"; else echo "FAIL $what"; fail=$((fail + 1)); fi
}
has() { grep -qF -- "$2" "$1"; }
hasNot() { ! grep -qF -- "$2" "$1"; }
block() { awk -v head="==== $2 ====" '/^==== / { on = $0 == head } on' "$1"; } # FILE NAME

"$B/tools/source-notices.sh" "$B/src/macho-runtime" >"$T/notices" || exit 1

# Files that start with a revision id or another comment before the license.
while IFS='|' read -r file holder; do
  block "$T/notices" "$file" >"$T/block"
  check "$file: $holder" has "$T/block" "$holder"
done <<'LIST'
libc/bsd/fmtcheck.c|Copyright (c) 2000 The NetBSD Foundation, Inc.
libc/bsd/ip6opt.c|WIDE Project
libc/bsd/rb.c|Copyright (c) 2001 The NetBSD Foundation, Inc.
libc/bsd/rbtree.h|Copyright (c) 2001 The NetBSD Foundation, Inc.
libc/bsd/rthdr.c|WIDE Project
libc/bsd/unvis.c|The Regents of the University of California
libc/bsd/vis.c|Copyright (c) 1999, 2005 The NetBSD Foundation, Inc.
libc/io/readpassphrase.c|Todd C. Miller
LIST

# Every copyright line of every C source, in the notices of that source. Not ours, which the LICENSE covers.
: >"$T/missing"
while IFS= read -r f; do
  block "$T/notices" "${f#"$B/src/macho-runtime/"}" >"$T/block"
  grep -I 'Copyright' "$f" | grep -vE 'Copyright \(C\) [0-9]+ by Thomas Poechtrager' | while IFS= read -r line; do
    grep -qF -- "$line" "$T/block" || printf '%s: %s\n' "$f" "$line" >>"$T/missing"
  done
done < <(find "$B/src/macho-runtime" -type f \( -name '*.[chmS]' -o -name '*.cpp' \))
cat "$T/missing"
check "the copyright lines of all C sources" test ! -s "$T/missing"

mkdir "$T/src"
printf '/* $Id$ */\n\n// more\n/* Copyright A */\n\n/*\n * terms\n */\n#include <x.h>\n/* Copyright B */\n' >"$T/src/two.c"
printf '#include <x.h>\n/* Copyright C */\n' >"$T/src/late.c"
printf '/* Copyright D */ int value;\n' >"$T/src/same.c"
ours='/* Copyright (C) 2026 by Thomas Poechtrager\n   SPDX-License-Identifier: MIT */\n'
printf "$ours"'\nint value;\n' >"$T/src/ours.c"
printf "$ours"'\n/* Copyright E */\nint value;\n' >"$T/src/both.c"
"$B/tools/source-notices.sh" "$T/src" >"$T/made"
check "no file with our notice only" hasNot "$T/made" "ours.c"
check "a file with our notice and another one" has "$T/made" "Copyright E"
check "with ours" has "$T/made" "Thomas Poechtrager"
check "all comments in front of the code" has "$T/made" "Copyright A"
check "the comment after the notice" has "$T/made" " * terms"
check "nothing behind the code" hasNot "$T/made" "Copyright B"
check "no file without a notice in front" hasNot "$T/made" "late.c"
check "a comment on the line of the first code" has "$T/made" "Copyright D"
check "without the code" hasNot "$T/made" "int value"

# A failure of a step must not leave a list that looks complete.
mkdir "$T/bin"
printf '#!/bin/sh\nexit 2\n' >"$T/bin/sort"
chmod +x "$T/bin/sort"
fails() { ! "$@" >/dev/null 2>&1; }
check "a failure of sort" fails env PATH="$T/bin:$PATH" "$B/tools/source-notices.sh" "$T/src"
mv "$T/bin/sort" "$T/bin/grep"
check "a failure of grep" fails env PATH="$T/bin:$PATH" "$B/tools/source-notices.sh" "$T/src"

check "release.sh uses the script" has "$B/tools/release.sh" 'tools/source-notices.sh'

[ "$fail" = 0 ] || { echo "$fail failed"; exit 1; }
