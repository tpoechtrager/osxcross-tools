#!/usr/bin/env bash
#
# Compares osxcross-codesign with Apple's codesign. Not part of
# tests/run.sh: the second step needs a Mac.
#
#   macos-check.sh prepare <dir>   (Linux) signs programs and an app in
#                                  <dir> and writes what this codesign
#                                  prints for them into <dir>/ours/
#   macos-check.sh check <dir>     (macOS) runs Apple's codesign -v
#                                  --strict, -d with each verbosity, -r-
#                                  and --entitlements, and spctl, and
#                                  compares the output of -d with ours
#
# prepare needs ./codesign (make) and a Clang with ld64.lld in PATH or in
# CODESIGN_TEST_CLANG. Copy <dir> to the Mac, for example with tar.

set -u

mode=${1:-}
dir=${2:-}

if [ -z "$mode" ] || [ -z "$dir" ]; then
  echo "usage: macos-check.sh prepare|check <dir>" 1>&2
  exit 2
fi

root=$(cd "$(dirname "$0")/../.." && pwd)

# The files to compare, relative to <dir>.
files() {
  (cd "$dir" && find . -path ./ours -prune -o \( -name '*.app' -o \
     \( -type f -perm -u+x ! -path '*.app/*' \) \) -print | sort)
}

prepare() {
  local codesign=$root/codesign clang=${CODESIGN_TEST_CLANG:-}/clang
  [ -n "${CODESIGN_TEST_CLANG:-}" ] || clang=clang
  mkdir -p "$dir/ours" || exit 1
  printf 'int main(void) { return 0; }\n' > "$dir/main.c"

  local target
  for target in arm64-apple-macos11 x86_64-apple-macos10.13 \
                arm64e-apple-macos11 x86_64-apple-macos10.9; do
    TMPDIR=$dir "$clang" -target "$target" -nostdlib -fuse-ld=lld \
      -Wl,-e,_main -o "$dir/$target" "$dir/main.c" || exit 1
    "$codesign" -f -s - "$dir/$target" || exit 1
  done

  cp "$dir/arm64-apple-macos11" "$dir/runtime"
  "$codesign" -f -s - -o runtime -i com.example.runtime "$dir/runtime"
  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<plist version="1.0"><dict>' \
    '<key>com.apple.security.get-task-allow</key><true/>' \
    '</dict></plist>' > "$dir/entitlements.plist"
  cp "$dir/arm64-apple-macos11" "$dir/entitled"
  "$codesign" -f -s - --entitlements "$dir/entitlements.plist" \
    "$dir/entitled"

  local app=$dir/Example.app/Contents
  mkdir -p "$app/MacOS" "$app/Resources/en.lproj"
  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<plist version="1.0"><dict>' \
    '<key>CFBundleIdentifier</key><string>com.example.app</string>' \
    '<key>CFBundleExecutable</key><string>Example</string>' \
    '</dict></plist>' > "$app/Info.plist"
  cp "$dir/arm64-apple-macos11" "$app/MacOS/Example"
  cp "$dir/x86_64-apple-macos10.13" "$app/MacOS/helper"
  echo resource > "$app/Resources/file.txt"
  echo '"a" = "b";' > "$app/Resources/en.lproj/Localizable.strings"
  "$codesign" -f -s - --deep "$dir/Example.app" || exit 1

  local file name
  while read -r file; do
    name=$(echo "${file#./}" | tr / _)
    for level in v vv vvv vvvv; do
      (cd "$dir" && "$codesign" -d$level "$file") \
        > "$dir/ours/$name.d$level" 2>&1
    done
    (cd "$dir" && "$codesign" -d -r- "$file") > "$dir/ours/$name.r" 2>&1
    (cd "$dir" && "$codesign" -d --entitlements - "$file") \
      > "$dir/ours/$name.ent" 2>/dev/null
  done < <(files)

  echo "prepared $dir; copy it to the Mac and run: macos-check.sh check <dir>"
}

check() {
  local file name level failed=0 compared=0 differ=0
  while read -r file; do
    name=$(echo "${file#./}" | tr / _)

    if ! (cd "$dir" && codesign -v --strict --deep -vvvv "$file"); then
      echo "FAIL codesign -v --strict: $file"
      failed=$((failed + 1))
    fi

    (cd "$dir" && spctl --assess --type execute -vv "$file") || true

    for level in v vv vvv vvvv; do
      # Executable= has the absolute path, which differs between machines.
      if ! diff <(cd "$dir" && codesign -d$level "$file" 2>&1 |
                  grep -v '^Executable=') \
                <(grep -v '^Executable=' "$dir/ours/$name.d$level"); then
        echo "DIFF codesign -d$level: $file"
        differ=$((differ + 1))
      fi
      compared=$((compared + 1))
    done

    diff <(cd "$dir" && codesign -d -r- "$file" 2>/dev/null) \
         <(grep -v '^Executable=' "$dir/ours/$name.r") ||
      { echo "DIFF codesign -d -r-: $file"; differ=$((differ + 1)); }
    diff <(cd "$dir" && codesign -d --entitlements - "$file" 2>/dev/null) \
         "$dir/ours/$name.ent" ||
      { echo "DIFF codesign -d --entitlements -: $file"; differ=$((differ + 1)); }
  done < <(files)

  echo "verification failures: $failed; differing outputs: $differ" \
       "($compared -d outputs compared)"
  [ "$failed" -eq 0 ] && [ "$differ" -eq 0 ]
}

case $mode in
  prepare) prepare ;;
  check) check ;;
  *) echo "usage: macos-check.sh prepare|check <dir>" 1>&2; exit 2 ;;
esac
