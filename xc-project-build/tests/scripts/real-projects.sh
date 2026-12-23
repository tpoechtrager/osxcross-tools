#!/usr/bin/env bash
# Clones the open source projects of real-projects.txt, builds them with
# xc-project-build and the OSXCross in PATH, and compares the exit code with
# the expected result of each line. The projects are not part of the
# repository; they are cloned into the work directory.
#
# Usage: real-projects.sh [--list FILE] [--only TEXT] WORKDIR
#
#   --list FILE   the list (default: real-projects.txt next to the script)
#   --only TEXT   only the lines that contain TEXT
#
# Variables: XCODEBUILD (default: the link xcodebuild of the
# repository), CODESIGN
# (osxcross-codesign, passed on to the program).
#
# Each line of the list is "URL | commit | arguments | result". The clone
# has the submodules of the commit, and the arguments run in its root. A
# result of "builds" expects exit code 0, anything else ("fails:
# <reason>") a failure. Products go to
# WORKDIR/products/<line>, logs to WORKDIR/logs/<line>.log; for each
# Mach-O file of the products, the platform, minos and sdk of
# LC_BUILD_VERSION are printed.

set -u

here=$(cd "$(dirname "$0")" && pwd)
list=$here/real-projects.txt
only=
xcodebuild=${XCODEBUILD:-$here/../../xcodebuild}

while [ $# -gt 0 ]; do
  case $1 in
    --list) list=$2; shift 2 ;;
    --only) only=$2; shift 2 ;;
    -*) echo "unknown option $1" >&2; exit 2 ;;
    *) break ;;
  esac
done

if [ $# -ne 1 ]; then
  echo "usage: $0 [--list FILE] [--only TEXT] WORKDIR" >&2
  exit 2
fi

work=$(mkdir -p "$1" && cd "$1" && pwd)
mkdir -p "$work/src" "$work/logs" "$work/products"
failed=0
number=0

trim() {
  local text=$1
  text=${text#"${text%%[![:space:]]*}"}
  printf '%s' "${text%"${text##*[![:space:]]}"}"
}

# clone URL COMMIT: prints the directory of the clone at COMMIT.
clone() {
  local name
  name=$(basename "$1" .git)
  local dir=$work/src/$name

  if [ ! -d "$dir/.git" ]; then
    git init -q "$dir" && git -C "$dir" remote add origin "$1" || return 1
  fi

  if [ "$(git -C "$dir" rev-parse -q --verify HEAD 2>/dev/null)" != "$2" ]; then
    git -C "$dir" fetch -q --depth 1 origin "$2" &&
      git -C "$dir" checkout -q --force FETCH_HEAD &&
      git -C "$dir" submodule -q update --init --recursive --depth 1 ||
      return 1
  fi

  printf '%s\n' "$dir"
}

# products DIR: the build version of each Mach-O file below DIR.
products() {
  find "$1" -type f ! -path '*/Intermediates.noindex/*' ! -path '*.build/*' \
    ! -path '*.dSYM/*' | sort | while read -r file; do
    case $(file -b "$file") in
      *Mach-O*|*"ar archive"*) ;;
      *) continue ;;
    esac
    versions=$(xcrun otool -arch all -l "$file" 2>/dev/null |
      awk '/LC_BUILD_VERSION/ { b = 1 }
           b && $1 ~ /^(platform|minos|sdk)$/ { printf "%s %s ", $1, $2 }
           b && $1 == "ntools" { b = 0; print "" }' | sort -u | tr '\n' ' ')
    printf '      %s: %s\n' "${file#"$1"/}" "$versions"
  done
}

while IFS= read -r line; do
  case $line in
    ''|'#'*) continue ;;
  esac

  number=$((number + 1))

  if [ -n "$only" ] && [[ $line != *"$only"* ]]; then
    continue
  fi

  IFS='|' read -r url commit args expected <<<"$line"
  url=$(trim "$url")
  commit=$(trim "$commit")
  args=$(trim "$args")
  expected=$(trim "$expected")

  if ! dir=$(clone "$url" "$commit"); then
    echo "$number: $url: cannot clone $commit"
    failed=1
    continue
  fi

  out=$work/products/$number
  rm -rf "$out"
  # The arguments of the list are quoted as in a shell.
  eval "argv=($args)"

  if [[ " $args " == *" -scheme "* ]]; then
    argv+=(-derivedDataPath "$out")
  else
    argv+=("SYMROOT=$out")
  fi

  (cd "$dir" && "$xcodebuild" "${argv[@]}") >"$work/logs/$number.log" 2>&1
  code=$?

  if [ "$expected" = builds ] && [ $code -eq 0 ]; then
    status=ok
  elif [ "$expected" != builds ] && [ $code -ne 0 ]; then
    status=ok
  else
    status=DIFFERENT
    failed=1
  fi

  echo "$number: $status: $(basename "$url" .git) $args: exit $code," \
    "expected: $expected"

  if [ $code -eq 0 ] && [ -d "$out" ]; then
    products "$out"
  fi
done <"$list"

exit $failed
