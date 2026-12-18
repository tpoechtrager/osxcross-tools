#!/bin/sh
#
# Makes the source of libbz2 (bzip2 1.0.8) available for bzip2.mk.
#
# Usage: fetch.sh <download dir> <destination dir>
#
# Downloads the release tarball named in bzip2.version into <download dir>
# (unless it is there already), checks its SHA-256 and unpacks it into
# <destination dir>, which then holds bzlib.c and the other
# files of the tarball. Nothing is done if <destination dir> was
# made from the same tarball before.
#
# BZIP2_SOURCE=<tarball> uses that file instead of downloading it; the
# SHA-256 is checked as well. (A directory in BZIP2_SOURCE is used by bzip2.mk
# without this script.)

set -eu

here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=bzip2.version
. "$here/bzip2.version"

if [ $# -ne 2 ]; then
  echo "usage: fetch.sh <download dir> <destination dir>" 1>&2
  exit 2
fi

download=$1
dest=$2
stamp=$dest/.fetched
want="$BZIP2_VERSION $BZIP2_SHA256 ${BZIP2_SOURCE:-}"

if [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
  exit 0
fi

fail() {
  echo "bzip2: $*" 1>&2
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
         "and set BZIP2_SOURCE=<file>"
  fi
}

if [ -n "${BZIP2_SOURCE:-}" ]; then
  tarball=$BZIP2_SOURCE
  [ -f "$tarball" ] || fail "BZIP2_SOURCE is not a file or a directory: $tarball"
else
  tarball=$download/bzip2-$BZIP2_VERSION.tar.gz
  if [ ! -f "$tarball" ]; then
    mkdir -p "$download"
    echo "bzip2: downloading $BZIP2_URL" 1>&2
    rm -f "$tarball.part"
    get "$BZIP2_URL" "$tarball.part" || { rm -f "$tarball.part"; fail "download failed"; }
    mv "$tarball.part" "$tarball"
  fi
fi

have=$(sha256 "$tarball")
if [ "$have" != "$BZIP2_SHA256" ]; then
  fail "SHA-256 of $tarball is $have, expected $BZIP2_SHA256"
fi

rm -rf "$dest" "$dest.tmp"
mkdir -p "$dest.tmp"
tar xzf "$tarball" -C "$dest.tmp"
mv "$dest.tmp/bzip2-$BZIP2_VERSION" "$dest"
rmdir "$dest.tmp"
printf '%s\n' "$want" > "$stamp"
