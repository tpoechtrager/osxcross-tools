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
#   -w  also write to the image through a shadow file: create, delete and move
#       files, then check the file system again
#
# The image is attached read-only on a mount point of its own and detached
# again. An image that fsck rejects is not mounted. With -w only a new folder
# is written to, and one file of the image is deleted. If the image cannot be
# detached, or an attach names no device, the script stops, the work folder
# stays and its path is printed. Names with a newline cannot be compared. Exit
# status 0 if all checks passed.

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
unknown=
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
  return 1
}

# Removes the work folder, but never while something may be mounted in it: that
# would delete the files of the volume and the shadow file under it. rmdir
# fails on a mount point.
cleanup() {
  if [ -z "$unknown" ] && detach &&
    { [ ! -e "$work/mnt" ] || rmdir "$work/mnt"; }; then
    rm -rf "$work"
  else
    echo "not removed, detach the image first: $work" 1>&2
  fi
}

trap cleanup EXIT
trap 'exit 1' INT TERM HUP

# attach <options>: the output in $work/attach, the disk in $device
attach() {
  hdiutil attach -readonly -nobrowse -noautoopen -noautofsck "$@" "$image" \
    >"$work/attach" 2>&1 || {
    cat "$work/attach"
    return 1
  }

  find_device <"$work/attach"
}

# Sets $device from the output of an attach that succeeded. Without it, the
# image cannot be detached again.
find_device() {
  device=$(awk '/^\/dev\/disk/ { print $1; exit }')
  [ -n "$device" ] && return 0
  unknown=1
  fail "attach named no device"
  exit $status
}

# list <folder> <file>: one line for each entry below the folder, without the
# folder itself. The names are composed, as HFS+ stores them decomposed. Fails
# if anything cannot be read.
list() {
  rm -f "$work/unread"
  list_entries "$1" >"$work/list" &&
    [ ! -e "$work/unread" ] &&
    perl -CSD -MUnicode::Normalize -ne 'print NFC($_)' \
      <"$work/list" >"$work/composed" &&
    LC_ALL=C sort <"$work/composed" >"$2"
}

# A name with a newline in it fails too, as it would be read as two names.
list_entries() {
  (
    cd "$1" || exit 1
    newline=$(printf '\n_')
    split=$(find . -name "*${newline%_}*") && [ -z "$split" ] || exit 1
    find . -mindepth 1 ! -path './.fseventsd*' >"$work/names" || exit 1

    while IFS= read -r path; do
      if [ -L "$path" ]; then
        target=$(readlink "$path") || : >"$work/unread"
        echo "$path link $target"
      elif [ -d "$path" ]; then
        meta=$(stat -f '%Lp %m' "$path") || : >"$work/unread"
        echo "$path folder $meta"
      else
        meta=$(stat -f '%Lp %z %l %m' "$path") || : >"$work/unread"
        sum=$(shasum <"$path") || : >"$work/unread"
        echo "$path file $meta ${sum%% *}"
      fi

      xattr -s "$path" >"$work/attributes" &&
        LC_ALL=C sort "$work/attributes" >"$work/sorted" || : >"$work/unread"

      while IFS= read -r name; do
        case $name in
        "" | com.apple.provenance) continue ;;
        esac

        value=$(xattr -s -px "$name" "$path") || : >"$work/unread"
        sum=$(printf '%s\n' "$value" | shasum) || : >"$work/unread"
        echo "$path attribute $name ${sum%% *}"
      done <"$work/sorted"
    done <"$work/names"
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
  detach || exit $status
else
  fail "attach -nomount"
  checked=1
fi

# The kernel is not given a file system that fsck rejects.
[ $checked = 0 ] || exit $status

if attach -mountpoint "$work/mnt"; then
  if [ -n "$expected" ]; then
    if list "$expected" "$work/expected" && list "$work/mnt" "$work/volume"; then
      diff "$work/expected" "$work/volume" || fail "contents"
      echo "$(wc -l <"$work/volume") lines compared"
    else
      fail "cannot list the files"
    fi
  fi

  for app in "$work/mnt"/*.app; do
    [ -d "$app" ] || continue
    codesign --verify --deep --strict "$app" || fail "codesign $app"
  done

  diskutil info "$work/mnt" | grep -E 'Volume Name|File System Personality'
  detach || exit $status
else
  fail "mount"
fi

# Files are written through a shadow file, which takes the changes, so that the
# image stays as it is whatever its size.
write_shadow() {
  out=$(hdiutil attach -nobrowse -noautoopen -noautofsck -owners off \
    -shadow "$work/shadow" -mountpoint "$work/mnt" "$image") || return 1
  find_device <<END
$out
END

  # A new folder: names of the image could be links that lead out of it.
  new=$(mktemp -d "$work/mnt/written.XXXXXX") &&
    mkdir "$new/sub" &&
    dd if=/dev/urandom of="$new/file" bs=65536 count=4 2>/dev/null &&
    cp "$new/file" "$new/copy" &&
    mv "$new/copy" "$new/sub/moved" &&
    cmp "$new/file" "$new/sub/moved" &&
    rm "$new/file" || return 1

  # One of the files that the image had.
  old=$(find "$work/mnt" -type f ! -path "$new/*" ! -path '*/.fseventsd/*' |
    head -n 1)
  [ -z "$old" ] || rm -f "$old" || return 1
  detach || return 1

  attach -shadow "$work/shadow" -nomount || return 1
  check_file_system
}

if [ -n "$write" ]; then
  write_shadow || fail "writing to the image"
  detach || exit $status
fi

[ $status = 0 ] && echo "all checks passed: $image"
exit $status
