#!/bin/sh
# Unpack the SDK archives in a directory (default sdks/, or $1) into it: unpack-sdks.sh [dir]
#
# Formats: .tar.xz, .tar.gz, .tgz, .tar.bz2, .tar.zst, .tar and .zip. The SDK directory is the one top
# directory of the archive, whatever the archive is called. The archive is unpacked into a hidden
# directory first, so an interrupted run leaves no half SDK.
#
# Each unpacked archive gets a stamp .unpacked.<archive> next to the SDK with the size and mtime of the
# archive and the name of the directory. A later run skips an archive whose stamp matches and replaces the
# directory when the archive changed. A directory without a stamp (one the user put there) is never
# touched, and the archive for it is skipped with a warning.

dir=${1:-sdks}
[ -d "$dir" ] || exit 0
cd "$dir" || exit 1

warn() { echo "unpack-sdks: $*" >&2; }

# "size mtime" of the file a link points to; GNU stat first, then BSD and macOS stat.
fileid() {
  stat -L -c '%s %Y' "$1" 2>/dev/null || stat -L -f '%z %m' "$1"
}

# Write the decompressed tar stream (or the zip file's name for unzip) of $1.
decompress() {
  case $1 in
    *.tar.xz) xz -dc "$1" ;;
    *.tar.gz | *.tgz) gzip -dc "$1" ;;
    *.tar.bz2) bzip2 -dc "$1" ;;
    *.tar.zst) zstd -dc "$1" ;;
    *.tar) cat "$1" ;;
  esac
}

# Print the first path component of the first entry of the archive.
top_name() {
  case $1 in
    *.zip) unzip -Z1 "$1" ;;
    *) decompress "$1" | tar tf - ;;
  esac 2>/dev/null | sed -e 's|^\./||' -e '/^$/d' -e 's|/.*||' | head -n 1
}

# Print the stamp file that owns directory $1, if any.
stamp_of() {
  for s in .unpacked.*; do
    [ -f "$s" ] && [ "$(sed -n 2p "$s")" = "$1" ] && { echo "$s"; return 0; }
  done
  return 1
}

# Remove what an interrupted run left behind.
rm -rf .unpack.*

for a in *.tar.xz *.tar.gz *.tgz *.tar.bz2 *.tar.zst *.tar *.zip; do
  [ -f "$a" ] || continue
  stamp=.unpacked.$a
  id=$(fileid "$a") || continue
  if [ -f "$stamp" ] && [ "$(sed -n 1p "$stamp")" = "$id" ] && [ -d "$(sed -n 2p "$stamp")" ]; then
    continue
  fi

  case $a in
    *.zip) tool=unzip ;;
    *.tar.xz) tool=xz ;;
    *.tar.gz | *.tgz) tool=gzip ;;
    *.tar.bz2) tool=bzip2 ;;
    *.tar.zst) tool=zstd ;;
    *) tool=tar ;;
  esac
  command -v "$tool" >/dev/null 2>&1 || { warn "$a: '$tool' is not installed, skipped"; continue; }

  name=$(top_name "$a")
  case $name in
    '' | . | ..) warn "$a: no top directory found, skipped"; continue ;;
  esac
  owner=$(stamp_of "$name")
  if [ -e "$name" ] || [ -L "$name" ]; then
    if [ -z "$owner" ]; then
      warn "$a: $dir/$name exists and was not unpacked from an archive, skipped"
      continue
    elif [ "$owner" != "$stamp" ]; then
      warn "$a: $dir/$name comes from ${owner#.unpacked.}, skipped"
      continue
    fi
  fi

  echo "Unpacking $a ..."
  tmp=$(mktemp -d .unpack.XXXXXX) || exit 1
  case $a in
    *.zip) unzip -q "$a" -d "$tmp" ;;
    *) decompress "$a" | tar xf - -C "$tmp" ;;
  esac || { warn "$a: unpacking failed"; rm -rf "$tmp"; continue; }
  if [ ! -d "$tmp/$name" ] || [ "$(ls -A "$tmp" | wc -l)" -ne 1 ]; then
    warn "$a: expected the single directory $name, skipped"
    rm -rf "$tmp"
    continue
  fi
  # The stamp comes before the new directory, so a directory is never taken for newer than it is.
  [ -d "$name" ] && mv "$name" "$tmp/replaced"
  printf '%s\n%s\n' "$id" "$name" >"$stamp"
  mv "$tmp/$name" "$name"
  rm -rf "$tmp"
done
exit 0
