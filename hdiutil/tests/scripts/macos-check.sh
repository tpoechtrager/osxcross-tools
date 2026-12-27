#!/bin/sh
#
# Checks an image made by hdiutil of OSXCross with the tools of macOS:
# hdiutil verify, fsck_hfs, mounting and, with a folder, a comparison of the
# volume with it (names, modes, sizes, link counts, mtimes, extended
# attributes and contents). Applications in the volume are checked with
# codesign. Only for images that are not damaged.
#
# Usage: macos-check.sh <image.dmg> [<folder>]
#
# The image is attached read-only on a mount point of its own and detached
# again. Exit status 0 if all checks passed.

image=$1
expected=$2

if [ "$(uname -s)" != Darwin ] || [ ! -f "$image" ]; then
  echo "usage (on macOS): $0 <image.dmg> [<folder>]" 1>&2
  exit 2
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/macos-check.XXXXXX") || exit 1
mkdir "$work/mnt" || exit 1
device=
status=0

fail() {
  echo "FAILED: $1"
  status=1
}

detach() {
  [ -n "$device" ] || return 0

  for attempt in 1 2 3 4 5; do
    if hdiutil detach "$device" >/dev/null 2>&1; then
      device=
      return 0
    fi

    sleep 2
  done

  fail "cannot detach $device"
}

trap 'detach; rm -rf "$work"' EXIT
trap 'exit 1' INT TERM HUP

# attach <options>: the output in $work/attach, the disk in $device
attach() {
  hdiutil attach -readonly -nobrowse -noautoopen -noautofsck "$@" "$image" \
    >"$work/attach" 2>&1 || {
    cat "$work/attach"
    return 1
  }

  device=$(awk '/^\/dev\/disk/ { print $1; exit }' "$work/attach")
  [ -n "$device" ]
}

# One line for each entry below the folder, without the folder itself. The
# names are composed, as HFS+ stores them decomposed.
list() {
  list_entries "$1" | iconv -f UTF-8-MAC -t UTF-8 | LC_ALL=C sort
}

list_entries() {
  (
    cd "$1" || exit 1
    find . -mindepth 1 ! -path './.fseventsd*' |
      while IFS= read -r path; do
        if [ -L "$path" ]; then
          echo "$path link $(readlink "$path")"
        elif [ -d "$path" ]; then
          echo "$path folder $(stat -f '%Lp %m' "$path")"
        else
          echo "$path file $(stat -f '%Lp %z %l %m' "$path")" \
            "$(shasum <"$path" | cut -c1-40)"
        fi

        xattr -s "$path" 2>/dev/null | grep -v '^com\.apple\.provenance$' |
          LC_ALL=C sort |
          while IFS= read -r name; do
            echo "$path attribute $name" \
              "$(xattr -s -px "$name" "$path" | shasum | cut -c1-40)"
          done
      done
  )
}

hdiutil verify -quiet "$image" || fail "hdiutil verify"

if attach -nomount; then
  slice=$(awk '$2 == "Apple_HFS" { print $1; exit }' "$work/attach")
  fsck_hfs -n "${slice:-$device}" >"$work/fsck" 2>&1 || {
    cat "$work/fsck"
    fail "fsck_hfs"
  }
  detach
else
  fail "attach -nomount"
fi

if attach -mountpoint "$work/mnt"; then
  if [ -n "$expected" ]; then
    list "$expected" >"$work/expected"
    list "$work/mnt" >"$work/volume"
    diff "$work/expected" "$work/volume" || fail "contents"
    echo "$(wc -l <"$work/volume") lines compared"
  fi

  for app in "$work/mnt"/*.app; do
    [ -d "$app" ] || continue
    codesign --verify --deep --strict "$app" || fail "codesign $app"
  done

  diskutil info "$work/mnt" | grep -E 'Volume Name|File System Personality'
  detach
else
  fail "mount"
fi

[ $status = 0 ] && echo "all checks passed: $image"
exit $status
