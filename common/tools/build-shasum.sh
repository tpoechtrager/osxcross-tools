#!/bin/sh
#
# Builds the checksum tool "shasum" (shasum.cpp with shasum.mk) into a
# directory and prints the path of the program. For scripts that verify
# downloads on a system without sha256sum, shasum and sha256.
#
# Usage: build-shasum.sh <directory> <name for messages>
#
#   HOST_CXX=...  the C++ compiler of the build machine (default: c++)
#   MAKE=...      GNU make (default: gmake if there is one, else make)
#
# Nothing but the path goes to standard output. The tool is kept and built
# again only for another compiler. Scripts that run at the same time take turns
# with lock.sh, so that one of them builds it.

# --locked: this process holds the lock.
if [ "${1:-}" = --locked ]; then locked=1; shift; else locked=; fi

if [ $# -ne 2 ]; then
  echo "usage: build-shasum.sh <directory> <name for messages>" 1>&2
  exit 2
fi

here=$(cd "$(dirname "$0")" && pwd) || exit 1
tooldir=$1
name=$2
tool=$tooldir/shasum
hostcxx=${HOST_CXX:-c++}

fail() {
  echo "$name: $*" 1>&2
  exit 1
}

if [ -x "$tool" ] && [ "$(cat "$tool.stamp" 2>/dev/null)" = "$hostcxx" ]; then
  printf '%s\n' "$tool"
  exit 0
fi

if [ -z "$locked" ]; then
  exec sh "$here/../lock.sh" "$tool.lock" \
    sh "$here/build-shasum.sh" --locked "$tooldir" "$name"
fi

if [ -n "${MAKE:-}" ]; then
  gnuMake=$MAKE
elif command -v gmake >/dev/null 2>&1; then
  gnuMake=gmake
else
  gnuMake="make"
fi

mkdir -p "$tooldir" || exit 1
echo "$name: building the checksum tool with $hostcxx" 1>&2
rm -f "$tool.tmp"
"$gnuMake" -f "$here/shasum.mk" HOST_CXX="$hostcxx" OUT="$tool.tmp" 1>&2 ||
  fail "cannot build the checksum tool (common/tools/shasum.cpp) with" \
       "$hostcxx; set HOST_CXX=<compiler of this machine> or install" \
       "sha256sum, shasum or sha256"
abc=$(printf abc | "$tool.tmp" - | cut -d ' ' -f 1)

if [ "$abc" != ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad ]; then
  rm -f "$tool.tmp"
  fail "the checksum tool built with $hostcxx gives wrong results"
fi

mv "$tool.tmp" "$tool" || exit 1
printf '%s\n' "$hostcxx" > "$tool.stamp" || exit 1
printf '%s\n' "$tool"
