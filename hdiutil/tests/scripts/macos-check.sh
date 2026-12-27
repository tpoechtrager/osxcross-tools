#!/bin/sh
#
# Checks an image made by hdiutil of OSXCross with the tools of macOS:
# hdiutil verify, fsck_hfs or fsck_apfs, mounting and, with a folder, a
# comparison of the volume with it (names, modes, sizes, link counts, mtimes,
# extended attributes and contents). Applications in the volume are checked
# with codesign. Only for images that are not damaged.
#
# Usage: macos-check.sh [-w] <image.dmg> [<folder>]
#
#   -w  also write to a copy of the image: create, delete and move files, then
#       check the file system again
#
# The image is attached read-only on a mount point of its own and detached
# again. An image that fsck rejects is not mounted. Exit status 0 if all
# checks passed.

write=

if [ "$1" = -w ]; then
  write=1
  shift
fi

image=$1
expected=$2

if [ "$(uname -s)" != Darwin ] || [ ! -f "$image" ]; then
  echo "usage (on macOS): $0 [-w] <image.dmg> [<folder>]" 1>&2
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

# check_file_system: fsck of the attached image
check_file_system() {
  # The volume of an APFS container is a disk of its own, with this type.
  volume=$(awk '$2 ~ /^41504653-/ { print $1; exit }' "$work/attach")

  if [ -n "$volume" ]; then
    tool=fsck_apfs
  else
    tool=fsck_hfs
    volume=$(awk '$2 == "Apple_HFS" { print $1; exit }' "$work/attach")
  fi

  $tool -n "${volume:-$device}" >"$work/fsck" 2>&1 || {
    cat "$work/fsck"
    fail "$tool"
    return 1
  }
}

if attach -nomount; then
  check_file_system
  checked=$?
  detach
else
  fail "attach -nomount"
  checked=1
fi

# The kernel is not given a file system that fsck rejects.
[ $checked = 0 ] || exit $status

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

# Files are written to a copy that the kernel can change.
write_copy() {
  hdiutil convert "$image" -format UDRW -o "$work/copy.dmg" >/dev/null ||
    return 1
  image=$work/copy.dmg
  out=$(hdiutil attach -nobrowse -noautoopen -noautofsck -owners off \
    -mountpoint "$work/mnt" "$image") || return 1
  device=$(echo "$out" | awk '/^\/dev\/disk/ { print $1; exit }')

  mkdir "$work/mnt/written" &&
    dd if=/dev/urandom of="$work/mnt/written/file" bs=1048576 count=4 \
      2>/dev/null &&
    cp "$work/mnt/written/file" "$work/mnt/written/copy" &&
    mv "$work/mnt/written/copy" "$work/mnt/moved" &&
    cmp "$work/mnt/written/file" "$work/mnt/moved" &&
    rm "$work/mnt/written/file" || return 1

  # One of the files that the image had.
  old=$(find "$work/mnt" -type f ! -name moved ! -path '*/.fseventsd/*' |
    head -n 1)
  [ -z "$old" ] || rm -f "$old" || return 1
  detach

  attach -nomount || return 1
  check_file_system
}

if [ -n "$write" ]; then
  image_given=$image
  write_copy || fail "writing to a copy"
  detach
  image=$image_given
fi

[ $status = 0 ] && echo "all checks passed: $image"
exit $status
