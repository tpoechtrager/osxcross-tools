#!/bin/sh
#
# Makes the source of libdeflate available for libdeflate.mk.
#
# Usage: fetch.sh <download dir> <destination dir>
#
# Downloads the release tarball named in libdeflate.version into <download dir>
# (unless it is there already), checks its SHA-256 and unpacks it into
# <destination dir>, which then holds src/liblzma/ and the other
# directories of the tarball. Nothing is done if <destination dir> was
# made from the same tarball before.
#
# LIBDEFLATE_SOURCE=<tarball> uses that file instead of downloading it; the
# SHA-256 is checked as well. (A directory in LIBDEFLATE_SOURCE is used by libdeflate.mk
# without this script.)

set -eu

here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=libdeflate.version
. "$here/libdeflate.version"

if [ $# -ne 2 ]; then
  echo "usage: fetch.sh <download dir> <destination dir>" 1>&2
  exit 2
fi

download=$1
dest=$2
stamp=$dest/.fetched
want="$LIBDEFLATE_VERSION $LIBDEFLATE_SHA256 ${LIBDEFLATE_SOURCE:-}"

if [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
  exit 0
fi

fail() {
  echo "libdeflate: $*" 1>&2
  exit 1
}

sha256() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | cut -d ' ' -f 1
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | cut -d ' ' -f 1
  elif command -v sha256 >/dev/null 2>&1; then
    sha256 -q "$1"
  else
    fail "none of sha256sum, shasum and sha256 found"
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
         "and set LIBDEFLATE_SOURCE=<file>"
  fi
}

if [ -n "${LIBDEFLATE_SOURCE:-}" ]; then
  tarball=$LIBDEFLATE_SOURCE
  [ -f "$tarball" ] || fail "LIBDEFLATE_SOURCE is not a file or a directory: $tarball"
else
  tarball=$download/libdeflate-$LIBDEFLATE_VERSION.tar.gz
  if [ ! -f "$tarball" ]; then
    mkdir -p "$download"
    echo "libdeflate: downloading $LIBDEFLATE_URL" 1>&2
    rm -f "$tarball.part"
    get "$LIBDEFLATE_URL" "$tarball.part" || { rm -f "$tarball.part"; fail "download failed"; }
    mv "$tarball.part" "$tarball"
  fi
fi

have=$(sha256 "$tarball")
if [ "$have" != "$LIBDEFLATE_SHA256" ]; then
  fail "SHA-256 of $tarball is $have, expected $LIBDEFLATE_SHA256"
fi

rm -rf "$dest" "$dest.tmp"
mkdir -p "$dest.tmp"
tar xzf "$tarball" -C "$dest.tmp"
mv "$dest.tmp/libdeflate-$LIBDEFLATE_VERSION" "$dest"
rmdir "$dest.tmp"
printf '%s\n' "$want" > "$stamp"
