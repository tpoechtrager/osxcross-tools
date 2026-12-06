#!/usr/bin/env bash
#
# Compares osxcross-codesign with Apple's codesign. Not part of
# tests/run.sh: the second step needs a Mac.
#
#   macos-check.sh prepare <dir>   (Linux) writes unsigned programs,
#                                  libraries, universal files and bundles
#                                  to <dir>/input, the cases to
#                                  <dir>/cases and signs each case with
#                                  this codesign into <dir>/ours
#   macos-check.sh check <dir>     (macOS) signs the same cases with
#                                  Apple's codesign into <dir>/apple,
#                                  compares the results byte by byte,
#                                  verifies ours with Apple's codesign
#                                  and records Apple's output of -d, -r-,
#                                  --entitlements and -v in <dir>/shown
#   macos-check.sh compare <dir>   (Linux) prints the same with this
#                                  codesign for the files in <dir>/apple
#                                  and compares it with <dir>/shown
#
# prepare needs ./codesign (make), Python 3 and a Clang with ld64.lld and
# llvm-lipo in PATH or in CODESIGN_TEST_CLANG (the bin directory). Copy
# <dir> to the Mac and back with tar, which keeps the symbolic links.
#
# The check step runs with the bash 3.2 of macOS.

set -u

mode=${1:-}
dir=${2:-}

if [ -z "$mode" ] || [ -z "$dir" ]; then
  echo "usage: macos-check.sh prepare|check|compare <dir>" 1>&2
  exit 2
fi

root=$(cd "$(dirname "$0")/../.." && pwd)

# Cases in which Apple's codesign on macOS 26.0 (25A5279m) differs from
# the rules of Security-61901.120.67 (macOS 26.5) that this codesign
# follows, and files that it does not sign as Mach-O: "<case> <reason>".
expected() {
  cat <<'EOF'
ios14 macOS 26.0 uses 16 KiB pages for arm64 before iOS 16
ios10 macOS 26.0 uses 16 KiB pages for arm64 before iOS 16
fx-arm64-ios macOS 26.0 uses 16 KiB pages for arm64 before iOS 16
mobile.app macOS 26.0 uses 16 KiB pages for arm64 before iOS 16
watchos7 macOS 26.0 uses 16 KiB pages for arm64_32 before watchOS 9
watchos26 macOS 26.0 adds SHA-1 for watchOS 26
fx-universal64 macOS 26.0 signs 64-bit universal files as plain files
resources.bundle this codesign does not sign bundles without code
EOF
}

# The cases: "<name>|<input>|<arguments>". " ;; " separates several
# codesign commands. "@" stands for the path of the case; without it, the
# path is the last argument.
cases() {
  local fixture program
  for fixture in arm64-exe arm64e-exe arm64_32-exe x86_64-exe x86_64h-exe \
                 i386-exe armv7-exe armv7s-exe armv7k-exe armv7-versionmin \
                 x86_64-versionmin arm64-ios arm64-tvos arm64-iossim \
                 arm64-maccatalyst arm64-visionos arm64-driverkit \
                 arm64-zippered arm64-infoplist arm64-dylib arm64-bundle \
                 x86_64-dylib arm64-big x86_64-big universal universal3 \
                 universal64 universal-ios; do
    echo "fx-$fixture|fx-$fixture|-s -"
  done

  for program in macos11 macos10.13 macos10.9 macos10.11 macos10.11.4 \
                 ios14 ios10 ios16 iossim tvos10 tvos14 watchos7 watchos9 \
                 watchos26 xros catalyst ldsigned; do
    echo "$program|$program|-s -"
  done

  cat <<'EOF'
dylib|lib.dylib|-s -
bundle|plugin.so|-s -
infoplist|infoplist|-s -
fat2|fat2|-s -
fat3|fat3|-s -
fat-old|fat-old|-s -
runtime|macos11|-s - -o runtime
runtime-x86|macos10.13|-s - -o runtime --runtime-version 12.3.1
flags|macos11|-s - -o kill,hard,host,expires,library,restrict,enforcement,runtime
flags-number|macos11|-s - -o 0x10302
identifier|macos11|-s - -i com.example.given
prefix|macos10.9|-s - --prefix org.example.
entitlements|macos11|-s - --entitlements ../input/entitlements.plist
entitlements-old|macos10.9|-s - --entitlements ../input/entitlements.plist
entitlements-flags|macos11|-s - --entitlements ../input/flags.plist
entitlements-dylib|lib.dylib|-s - --entitlements ../input/entitlements.plist
entitlements-forced|lib.dylib|-s - --entitlements ../input/entitlements.plist --force-library-entitlements
requirement|macos11|-s - -r='designated => identifier "com.example.x"'
requirement-anchor|macos11|-s - -r='designated => anchor apple generic and identifier "com.example.x" and certificate leaf[subject.OU] = "ABCDE12345"'
sha1|macos11|-s - --digest-algorithm=sha1
sha1-sha256|macos11|-s - --digest-algorithm=sha1,sha256
sha256-old|macos10.9|-s - --digest-algorithm=sha256
sha384|macos11|-s - --digest-algorithm=sha384
pagesize|macos10.13|-s - --pagesize 16384
again|macos10.13|-s - -i first ;; -f -s -
again-smaller|macos11|-s - --entitlements ../input/entitlements.plist ;; -f -s -
preserve|macos11|-s - -i keep --entitlements ../input/entitlements.plist -o runtime ;; -f -s - --preserve-metadata=identifier,entitlements,flags
remove|macos10.13|-s - ;; --remove-signature
remove-fat|fat2|-s - ;; --remove-signature
remove-linker|ldsigned|--remove-signature
remove-unsigned|macos10.13|--remove-signature
app.app|App.app|-s - --deep
app-notype.app|NoType.app|-s - --deep
app-inside-out.app|App.app|-s - @/Contents/Frameworks/Lib.framework @/Contents/PlugIns/Plugin.bundle @/Contents/MacOS/helper @/Contents/Frameworks/libplain.dylib ;; -s - @
app-options.app|App.app|-s - --deep -i com.example.forced -o runtime --entitlements ../input/flags.plist
app-again.app|App.app|-s - --deep ;; -f -s - --deep
app-remove.app|App.app|-s - --deep ;; --remove-signature
framework.framework|Lib.framework|-s -
framework-noext|Lib.framework|-s -
mobile.app|Mobile.app|-s - --deep
resources.bundle|Res.bundle|-s -
EOF
}

# The inputs of the program cases, from main.c.
link() {
  local name=$1 target=$2
  shift 2
  TMPDIR=$dir "$clang" -target "$target" -nostdlib -fuse-ld=lld \
    -Wl,-e,_main -Wl,-no_adhoc_codesign "$@" -o "$dir/input/$name" \
    "$dir/main.c" || exit 1
}

plist() {
  local path=$1 identifier=$2 executable=$3 type=$4
  mkdir -p "$(dirname "$path")" || exit 1
  {
    echo '<?xml version="1.0" encoding="UTF-8"?>'
    echo '<plist version="1.0">'
    echo '<dict>'
    printf '\t<key>CFBundleIdentifier</key>\n\t<string>%s</string>\n' \
      "$identifier"
    [ -z "$executable" ] ||
      printf '\t<key>CFBundleExecutable</key>\n\t<string>%s</string>\n' \
        "$executable"
    [ -z "$type" ] ||
      printf '\t<key>CFBundlePackageType</key>\n\t<string>%s</string>\n' \
        "$type"
    echo '</dict>'
    echo '</plist>'
  } > "$path"
}

framework() {
  local path=$1 name=$2 library=$3
  mkdir -p "$path/Versions/A/Resources/en.lproj" "$path/Versions/A/Headers"
  cp "$library" "$path/Versions/A/$name"
  plist "$path/Versions/A/Resources/Info.plist" "com.example.$name" "$name" \
    FMWK
  echo '"k" = "v";' > "$path/Versions/A/Resources/en.lproj/Strings.strings"
  echo '// header' > "$path/Versions/A/Headers/$name.h"
  ln -s A "$path/Versions/Current"
  ln -s "Versions/Current/$name" "$path/$name"
  ln -s Versions/Current/Resources "$path/Resources"
  ln -s Versions/Current/Headers "$path/Headers"
}

# A macOS app with resources in subdirectories, symbolic links,
# localizations, a helper, a dylib, a framework and a plug-in.
app() {
  local contents=$1/Contents in=$dir/input
  mkdir -p "$contents/MacOS" "$contents/Resources/en.lproj" \
    "$contents/Resources/de.lproj" "$contents/Resources/Base.lproj" \
    "$contents/Resources/sub/deeper" "$contents/Frameworks" \
    "$contents/PlugIns/Plugin.bundle/Contents/MacOS"
  plist "$contents/Info.plist" com.example.app App "$2"
  printf 'APPL????' > "$contents/PkgInfo"
  cp "$in/macos11" "$contents/MacOS/App"
  cp "$in/macos10.13" "$contents/MacOS/helper"
  echo resource > "$contents/Resources/file.txt"
  echo deep > "$contents/Resources/sub/deeper/data.bin"
  ln -s file.txt "$contents/Resources/link.txt"
  ln -s sub "$contents/Resources/sublink"
  echo '"a" = "b";' > "$contents/Resources/en.lproj/Localizable.strings"
  echo '"a" = "c";' > "$contents/Resources/de.lproj/Localizable.strings"
  echo nib > "$contents/Resources/Base.lproj/Main.nib"
  framework "$contents/Frameworks/Lib.framework" Lib "$in/lib.dylib"
  plist "$contents/PlugIns/Plugin.bundle/Contents/Info.plist" \
    com.example.plugin Plugin BNDL
  cp "$in/plugin.so" "$contents/PlugIns/Plugin.bundle/Contents/MacOS/Plugin"
  cp "$in/lib-x86_64.dylib" "$contents/Frameworks/libplain.dylib"
}

makeInputs() {
  local in=$dir/input fixture
  mkdir -p "$in" "$dir/fixtures" || exit 1
  python3 "$root/tests/scripts/gen-fixtures.py" --out "$dir/fixtures" ||
    exit 1

  for fixture in "$dir"/fixtures/macho/*; do
    cp "$fixture" "$in/fx-$(basename "$fixture")"
  done

  printf 'int main(void) { return 0; }\n' > "$dir/main.c"
  link macos11 arm64-apple-macos11
  link macos10.13 x86_64-apple-macos10.13
  link macos10.9 x86_64-apple-macos10.9
  link macos10.11 x86_64-apple-macos10.11
  link macos10.11.4 x86_64-apple-macos10.11.4
  link ios14 arm64-apple-ios14
  link ios10 arm64-apple-ios10
  link ios16 arm64-apple-ios16
  link iossim arm64-apple-ios14-simulator
  link tvos10 arm64-apple-tvos10
  link tvos14 arm64-apple-tvos14
  link watchos7 arm64_32-apple-watchos7
  link watchos9 arm64_32-apple-watchos9
  link watchos26 arm64-apple-watchos26
  link xros arm64-apple-xros1
  link catalyst x86_64-apple-ios14-macabi
  link lib.dylib arm64-apple-macos11 -shared
  link lib-x86_64.dylib x86_64-apple-macos10.13 -shared
  link plugin.so arm64-apple-macos11 -bundle
  TMPDIR=$dir "$clang" -target arm64-apple-macos11 -nostdlib -fuse-ld=lld \
    -Wl,-e,_main -o "$in/ldsigned" "$dir/main.c" || exit 1
  plist "$dir/info.plist" com.example.tool "" ""
  link infoplist x86_64-apple-macos10.13 \
    "-Wl,-sectcreate,__TEXT,__info_plist,$dir/info.plist"
  "$lipo" -create "$in/macos10.13" "$in/macos11" -output "$in/fat2" &&
    "$lipo" -create "$in/macos10.13" "$in/fx-i386-exe" "$in/macos11" \
      -output "$in/fat3" &&
    "$lipo" -create "$in/macos10.9" "$in/macos11" -output "$in/fat-old" ||
    exit 1

  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<plist version="1.0"><dict>' \
    '<key>com.apple.security.get-task-allow</key><true/>' \
    '<key>keychain-access-groups</key>' \
    '<array><string>ABCDE12345.com.example</string></array>' \
    '<key>com.example.number</key><integer>42</integer>' \
    '<key>com.example.text</key><string>a &amp; b</string>' \
    '</dict></plist>' > "$in/entitlements.plist"
  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<plist version="1.0"><dict>' \
    '<key>get-task-allow</key><true/>' \
    '<key>dynamic-codesigning</key><true/>' \
    '<key>run-unsigned-code</key><false/>' \
    '</dict></plist>' > "$in/flags.plist"

  app "$in/App.app" APPL
  app "$in/NoType.app" ""
  framework "$in/Lib.framework" Lib "$in/lib.dylib"
  plist "$in/Mobile.app/Info.plist" com.example.mobile Mobile APPL
  cp "$in/ios14" "$in/Mobile.app/Mobile"
  echo assets > "$in/Mobile.app/Assets.car"
  plist "$in/Mobile.app/Frameworks/Shallow.framework/Info.plist" \
    com.example.shallow Shallow FMWK
  cp "$in/ios14" "$in/Mobile.app/Frameworks/Shallow.framework/Shallow"
  plist "$in/Res.bundle/Contents/Info.plist" com.example.resources "" BNDL
  mkdir -p "$in/Res.bundle/Contents/Resources" &&
    echo resource > "$in/Res.bundle/Contents/Resources/file.txt"
}

# Signs every case with codesign $1 into $2, with the output and exit
# status of each command in $2/<name>.log.
signCases() {
  local codesign=$1 out=$2 name input commands command rest
  mkdir -p "$out" || exit 1

  while IFS='|' read -r name input commands; do
    rm -rf "${out:?}/$name"
    cp -RP "$dir/input/$input" "$out/$name" || exit 1
    : > "$out/$name.log"
    rest=$commands

    while :; do
      case $rest in
        *' ;; '*) command=${rest%% ;; *}; rest=${rest#* ;; } ;;
        *) command=$rest; rest= ;;
      esac

      case $command in
        *@*) command=$(echo "$command" | sed "s#@#$name#g") ;;
        *) command="$command $name" ;;
      esac

      (cd "$out" && eval "\"$codesign\" $command") >> "$out/$name.log" 2>&1
      echo "exit $?" >> "$out/$name.log"
      [ -n "$rest" ] || break
    done
  done < "$dir/cases"
}

# What codesign $1 prints for each case in $2, into $3, without the
# directory in "Executable=". -v runs with one -v only: from -vv on,
# Apple's codesign lists nested code ("--prepared:", "--validated:") in
# an order that this codesign does not follow and does not print.
show() {
  local codesign=$1 from=$2 out=$3 name input commands args
  mkdir -p "$out" || exit 1

  while IFS='|' read -r name input commands; do
    (
      cd "$from" || exit 1
      for args in -dv -dvvvv '-d -r-' '-d --entitlements -' \
                  '-d --entitlements - --xml' '-v --strict -v'; do
        echo "== codesign $args"
        # shellcheck disable=SC2086
        "$codesign" $args "$name" 2>&1
        echo "exit $?"
      done
    ) | sed -e 's#^Executable=.*/\([^/]*\)$#Executable=\1#' > "$out/$name"
  done < "$dir/cases"
}

isExpected() {
  expected | grep -q "^$1 "
}

prepare() {
  clang=${CODESIGN_TEST_CLANG:+$CODESIGN_TEST_CLANG/}clang
  lipo=${CODESIGN_TEST_CLANG:+$CODESIGN_TEST_CLANG/}llvm-lipo

  if [ -e "$dir/input" ]; then
    echo "$dir/input exists; use an empty directory" 1>&2
    exit 1
  fi

  makeInputs
  cases > "$dir/cases"
  signCases "$root/codesign" "$dir/ours"
  echo "prepared $dir; copy it to the Mac and run: macos-check.sh check <dir>"
}

check() {
  local name input commands same=0 differ=0 known=0 failed=0
  rm -rf "${dir:?}/apple" "${dir:?}/shown"
  signCases codesign "$dir/apple"

  while IFS='|' read -r name input commands; do
    if ! diff "$dir/apple/$name.log" "$dir/ours/$name.log" > /dev/null; then
      echo "OUTPUT $name:"
      diff "$dir/apple/$name.log" "$dir/ours/$name.log"
    fi

    if diff -r "$dir/apple/$name" "$dir/ours/$name" > /dev/null 2>&1; then
      same=$((same + 1))
    elif isExpected "$name"; then
      known=$((known + 1))
      echo "EXPECTED $name: $(expected | grep "^$name " | cut -d' ' -f2-)"
    else
      differ=$((differ + 1))
      echo "DIFF $name"
    fi

    case $commands in
      *--remove-signature*) continue ;;
    esac

    isExpected "$name" && continue

    if grep -q '^exit 0' "$dir/ours/$name.log" &&
       ! (cd "$dir/ours" && codesign -v --strict --deep "$name" 2> /dev/null)
    then
      failed=$((failed + 1))
      echo "FAIL codesign -v --strict --deep: ours/$name"
    fi
  done < "$dir/cases"

  show codesign "$dir/apple" "$dir/shown"
  echo "identical: $same; expected differences: $known;" \
       "other differences: $differ; ours rejected by Apple: $failed"
  echo "copy $dir back and run: macos-check.sh compare <dir>"
  [ "$differ" -eq 0 ] && [ "$failed" -eq 0 ]
}

compare() {
  local name input commands differ=0 known=0 total=0
  rm -rf "${dir:?}/shown-ours"
  show "$root/codesign" "$dir/apple" "$dir/shown-ours"

  while IFS='|' read -r name input commands; do
    total=$((total + 1))

    if diff "$dir/shown/$name" "$dir/shown-ours/$name" > /dev/null; then
      continue
    elif isExpected "$name"; then
      known=$((known + 1))
      echo "EXPECTED $name"
    else
      differ=$((differ + 1))
      echo "DIFF $name:"
      diff "$dir/shown/$name" "$dir/shown-ours/$name" | head -20
    fi
  done < "$dir/cases"

  echo "cases: $total; expected differences: $known; other differences:" \
       "$differ"
  [ "$differ" -eq 0 ]
}

case $mode in
  prepare) prepare ;;
  check) check ;;
  compare) compare ;;
  *) echo "usage: macos-check.sh prepare|check|compare <dir>" 1>&2; exit 2 ;;
esac
