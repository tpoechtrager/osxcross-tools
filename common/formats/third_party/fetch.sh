#!/bin/sh
#
# Makes the source of a library available for its .mk file (xz, libdeflate,
# bzip2, lzfse).
#
# Usage: fetch.sh <library> <download dir> <destination dir>
#
# Reads <library>/<library>.version (<LIBRARY>_VERSION, <LIBRARY>_SHA256 and
# <LIBRARY>_URL, and <LIBRARY>_TARDIR if the top directory of the tarball is
# not <library>-<version>), downloads the release tarball into <download dir>
# (unless it is there already), checks its SHA-256 and unpacks it into
# <destination dir>, which then holds the directories of the tarball. Nothing
# is done if <destination dir> was made from the same tarball before.
#
# If the download fails, try <LIBRARY>_URL2 when set. Both URLs must
# supply the same tarball.
#
# <LIBRARY>_SOURCE=<tarball> (XZ_SOURCE, LIBDEFLATE_SOURCE, BZIP2_SOURCE,
# LZFSE_SOURCE)
# uses that file instead of downloading it; the SHA-256 is checked as well.
# (A directory in <LIBRARY>_SOURCE is used by the .mk file without this
# script.)
#
# The checksum comes from the first of sha256sum, shasum -a 256 and sha256
# that exists. If there is none, or OWN_SHASUM=1 is set, the script builds
# common/tools/shasum.cpp with HOST_CXX (default: c++, the compiler of the
# machine that runs the build, also in a cross build) into
# third_party/download/.

set -eu

here=$(cd "$(dirname "$0")" && pwd)

if [ $# -ne 3 ]; then
  echo "usage: fetch.sh <library> <download dir> <destination dir>" 1>&2
  exit 2
fi

name=$1
download=$2
dest=$3

if [ ! -f "$here/$name/$name.version" ]; then
  echo "fetch.sh: no such library: $name" 1>&2
  exit 2
fi

# shellcheck disable=SC1090
. "$here/$name/$name.version"

upper=$(printf '%s' "$name" | tr 'a-z' 'A-Z')
eval "version=\$${upper}_VERSION sha256=\$${upper}_SHA256 url=\$${upper}_URL"
eval "fallback=\${${upper}_URL2:-}"
eval "tardir=\${${upper}_TARDIR:-$name-$version}"
eval "source=\${${upper}_SOURCE:-}"
stamp=$dest/.fetched
want="$version $sha256 $source"

if [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
  exit 0
fi

fail() {
  echo "$name: $*" 1>&2
  exit 1
}

# Builds the checksum tool of common/tools/ and prints its path.
build_shasum() {
  tooldir=$here/download
  tool=$tooldir/shasum
  hostcxx=${HOST_CXX:-c++}

  if [ ! -x "$tool" ] ||
     [ "$(cat "$tool.stamp" 2>/dev/null)" != "$hostcxx" ]; then
    mkdir -p "$tooldir"
    echo "$name: building the checksum tool with $hostcxx" 1>&2
    rm -f "$tool.tmp"
    "${MAKE:-make}" -f "$here/../../tools/shasum.mk" \
      HOST_CXX="$hostcxx" OUT="$tool.tmp" 1>&2 ||
      fail "cannot build the checksum tool (common/tools/shasum.cpp) with" \
           "$hostcxx; set HOST_CXX=<compiler of this machine> or install" \
           "sha256sum, shasum or sha256"
    abc=$(printf abc | "$tool.tmp" - | cut -d ' ' -f 1)

    if [ "$abc" != ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad ]; then
      rm -f "$tool.tmp"
      fail "the checksum tool built with $hostcxx gives wrong results"
    fi

    mv "$tool.tmp" "$tool"
    printf '%s\n' "$hostcxx" > "$tool.stamp"
  fi

  printf '%s\n' "$tool"
}

file_sha256() {
  if [ -n "${OWN_SHASUM:-}" ] && [ "$OWN_SHASUM" != 0 ]; then
    "$(build_shasum)" "$1" | cut -d ' ' -f 1
  elif command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | cut -d ' ' -f 1
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | cut -d ' ' -f 1
  elif command -v sha256 >/dev/null 2>&1; then
    sha256 -q "$1"
  else
    "$(build_shasum)" "$1" | cut -d ' ' -f 1
  fi
}

# get <url> <file>: downloads with the first tool that exists.
get() {
  if command -v curl >/dev/null 2>&1; then
    curl -fsSL -o "$2" "$1"
  elif command -v wget >/dev/null 2>&1; then
    wget -q -O "$2" "$1"
  elif command -v fetch >/dev/null 2>&1; then
    fetch -q -o "$2" "$1"
  elif command -v ftp >/dev/null 2>&1; then
    ftp -o "$2" "$1"
  else
    fail "none of curl, wget, fetch and ftp found; download $1" \
         "and set ${upper}_SOURCE=<file>"
  fi
}

if [ -n "$source" ]; then
  tarball=$source
  [ -f "$tarball" ] ||
    fail "${upper}_SOURCE is not a file or a directory: $tarball"
else
  tarball=$download/$name-$version.tar.gz
  if [ ! -f "$tarball" ]; then
    mkdir -p "$download"
    echo "$name: downloading $url" 1>&2
    rm -f "$tarball.part"
    if ! get "$url" "$tarball.part"; then
      if [ -z "$fallback" ] || ! get "$fallback" "$tarball.part"; then
        rm -f "$tarball.part"
        fail "download failed"
      fi
    fi

    mv "$tarball.part" "$tarball"
  fi
fi

have=$(file_sha256 "$tarball")
if [ "$have" != "$sha256" ]; then
  fail "SHA-256 of $tarball is $have, expected $sha256"
fi

rm -rf "$dest" "$dest.tmp"
mkdir -p "$dest.tmp"
tar xzf "$tarball" -C "$dest.tmp"
mv "$dest.tmp/$tardir" "$dest"
rmdir "$dest.tmp"
printf '%s\n' "$want" > "$stamp"
