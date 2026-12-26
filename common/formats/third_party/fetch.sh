#!/bin/sh
#
# Makes the source of a library available for its .mk file (xz, libdeflate,
# bzip2, lzfse, mbedtls).
#
# Usage: fetch.sh <library> <download dir> <destination dir>
#
# Reads <library>/<library>.version (<LIBRARY>_VERSION, <LIBRARY>_SHA256 and
# <LIBRARY>_URL, <LIBRARY>_TARDIR if the top directory of the tarball is not
# <library>-<version>, and <LIBRARY>_SUFFIX=tar.bz2 if it is not a .tar.gz),
# downloads the release tarball into <download dir> (unless it is there
# already), checks its SHA-256 and unpacks it into <destination dir>, which then
# holds the directories of the tarball. Nothing is done if <destination dir> was
# made from the same tarball before.
#
# If the download fails, try <LIBRARY>_URL2 when set. Both URLs must
# supply the same tarball.
#
# <LIBRARY>_SOURCE=<tarball> (XZ_SOURCE, LIBDEFLATE_SOURCE, BZIP2_SOURCE,
# LZFSE_SOURCE, MBEDTLS_SOURCE) uses that file instead of downloading it; the
# SHA-256 is checked as well. (A directory in <LIBRARY>_SOURCE is used by the
# .mk file without this script.)
#
# NO_DOWNLOAD=<reason> makes a download that is needed an error.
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
eval "suffix=\${${upper}_SUFFIX:-tar.gz}"
stamp=$dest/.fetched
want="$version $sha256 $source"

if [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
  exit 0
fi

. "$here/fetch-common.sh"

if [ -n "$source" ]; then
  tarball=$source
  [ -f "$tarball" ] ||
    fail "${upper}_SOURCE is not a file or a directory: $tarball"
else
  tarball=$download/$name-$version.$suffix
  if [ ! -f "$tarball" ]; then
    [ -z "${NO_DOWNLOAD:-}" ] || fail "not downloaded: $NO_DOWNLOAD"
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

case $suffix in
tar.bz2) tar xjf "$tarball" -C "$dest.tmp" ;;
*) tar xzf "$tarball" -C "$dest.tmp" ;;
esac

mv "$dest.tmp/$tardir" "$dest"
rmdir "$dest.tmp"
printf '%s\n' "$want" > "$stamp"
