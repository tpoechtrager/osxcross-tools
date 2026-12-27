#!/usr/bin/env bash
#
# Compares osxcross-codesign with Apple's codesign. Not part of
# tests/run.sh: the second step needs a Mac.
#
#   macos-check.sh prepare <dir>   (Linux) writes unsigned programs,
#                                  libraries, universal files, bundles,
#                                  a test PKI and provisioning profiles
#                                  to <dir>/input, the cases to
#                                  <dir>/cases and signs each case with
#                                  this codesign into <dir>/ours
#   macos-check.sh check <dir>     (macOS) makes disk images with
#                                  hdiutil, signs the same cases with
#                                  Apple's codesign into <dir>/apple,
#                                  compares the results byte by byte,
#                                  verifies ours with Apple's codesign
#                                  and records Apple's output of -d, -r-,
#                                  --entitlements and -v in <dir>/shown
#   macos-check.sh prepare-real <dir> <bundles>
#                                  (Linux) instead of prepare: copies
#                                  each entry of the directory
#                                  <bundles>, such as apps and Mach-O
#                                  files of Xcode, to <dir>/input and
#                                  signs each with this codesign ad hoc
#                                  and with a certificate, with and
#                                  without --deep; check and compare
#                                  follow as for prepare
#   macos-check.sh compare <dir>   (Linux) prints the same with this
#                                  codesign for the files in <dir>/apple
#                                  and compares it with <dir>/shown;
#                                  signs the cases with a certificate
#                                  again with the signing times of
#                                  Apple's files, and the images of
#                                  hdiutil, and compares the bytes
#
# The cases "dmg-*" sign synthetic disk images (tests/scripts/fixtures/
# dmg.py). check also makes images with hdiutil (UDZO, UDBZ, ULFO, ULMO,
# UDRO, APFS and an encrypted one with the password "test") for the cases
# "hd-*" and "cert-hd-*", which compare signs with this codesign and
# compares byte by byte.
#
# prepare needs ./codesign (make), Python 3, openssl and a Clang with
# ld64.lld and llvm-lipo in PATH or in CODESIGN_TEST_CLANG (the bin
# directory). CODESIGN_TEST_IOS_CC, a C compiler for iOS with an SDK (such
# as arm64-apple-ios-clang of OSXCross), builds the programs of the iOS
# apps; without it, they are linked without libraries like the others.
# Copy <dir> to the Mac and back with tar, which keeps the symbolic links.
#
# The cases "cert-*" sign with the identities of tests/scripts/mkpki.sh.
# check imports them into a temporary keychain in <dir>. Apple's codesign
# finds an identity only in a keychain of the user's search list, so the
# script puts the keychain there while it signs, then restores the list
# and deletes the keychain. It changes no trust settings. The cases
# "cert-ts-*" get time-stamps from Apple's service
# (http://timestamp.apple.com/ts01), in prepare as well; compare does not
# sign them again.
#
# The check step runs with the bash 3.2 of macOS.

set -u

mode=${1:-}
dir=${2:-}

if [ -z "$mode" ] || [ -z "$dir" ]; then
  echo "usage: macos-check.sh prepare|check|compare <dir>" \
       "| prepare-real <dir> <bundles>" 1>&2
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
cert-ios-ec.app ECDSA signatures differ in the nonce, which Apple chooses at random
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
sha1|macos11|-s - --digest-algorithm=sha1,sha1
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
resource-only.bundle|Res.bundle|-s -
resource-shallow.bundle|ResShallow.bundle|-s -
resource-noid.bundle|ResNoId.bundle|-s -
resource-only.framework|ResOnly.framework|-s -
static.framework|Static.framework|-s -
static-fat.framework|StaticFat.framework|-s -
static-again.framework|StaticFat.framework|-s - ;; -f -s - --digest-algorithm=sha256
static-remove.framework|StaticFat.framework|-s - ;; --remove-signature
resource-options.bundle|Res.bundle|-s - -i com.example.given -o runtime,kill -r='designated => identifier "com.example.given"'
resource-sha256.bundle|Res.bundle|-s - --digest-algorithm=sha256
resource-entitlements.bundle|Res.bundle|-s - --entitlements ../input/entitlements.plist --force-library-entitlements
resource-again.bundle|Res.bundle|-s - ;; -f -s - --digest-algorithm=sha256
resource-preserve.bundle|Res.bundle|-s - -i keep -o kill ;; -f -s - --preserve-metadata=identifier,flags
resource-remove.bundle|Res.bundle|-s - ;; --remove-signature
app-resource.app|AppRes.app|-s - --deep
app-nested.app|Nested.app|-s - --deep
broken-unsigned.app|Nested.app|-s - --deep ;; --remove-signature @/Contents/MacOS/helper
broken-resigned.app|Nested.app|-s - --deep ;; -f -s - -i com.example.other @/Contents/PlugIns/Plugin.bundle
EOF

  # Signed with certificates as Xcode signs: the nested code first, the
  # app with its entitlements last. $CERT selects the keychain.
  local kind name input identity entitlements
  for kind in dev:StoreDev:DEV:dev dist:StoreDist:DIST:dist \
              iphone:StoreDist:IPHONE:dist ec:StoreDev:EC:dev \
              garbage:StoreGarbage:DEV:dev wrongent:StoreDev:DEV:wrong \
              expired:StoreExpired:DIST:dist noprofile:Store:DIST:dist; do
    IFS=: read -r name input identity entitlements <<CASE
$kind
CASE
    echo "cert-ios-$name.app|$input.app|-s \$ID_$identity \$CERT" \
         "@/Frameworks/Inner.framework ;; -s \$ID_$identity \$CERT" \
         "--entitlements ../input/ext.entitlements @/PlugIns/Ext.appex ;;" \
         "-s \$ID_$identity \$CERT --entitlements" \
         "../input/$entitlements.entitlements @"
  done

  cat <<'EOF'
cert-ios-exe|ios-program|-s $ID_DIST $CERT --entitlements ../input/dist.entitlements
cert-mac-store.app|MacStore.app|-s $ID_DIST $CERT --entitlements ../input/mac.entitlements
cert-mac-devid.app|MacApp.app|-s $ID_DEVID $CERT -o runtime
cert-mac-devid|macos11|-s $ID_DEVID $CERT -o runtime
cert-macos10.9|macos10.9|-s $ID_DEVID $CERT
cert-tvos14|tvos14|-s $ID_DIST $CERT
cert-watchos9|watchos9|-s $ID_DIST $CERT
cert-ts-dev|macos11|-s $ID_DEV $KEYCHAIN --timestamp
cert-ts-devid|macos11|-s $ID_DEVID $KEYCHAIN
cert-ts-devid.app|MacApp.app|-s $ID_DEVID $KEYCHAIN -o runtime --deep
cert-ts-dmg.dmg|small.dmg|-s $ID_DEVID $KEYCHAIN
ts-adhoc|macos11|-s - --timestamp
ts-none|macos11|-s - --timestamp=none
dmg-adhoc.dmg|small.dmg|-s -
dmg-mid.dmg|mid.dmg|-s -
dmg-identifier.dmg|small.dmg|-s - -i com.example.dmg
dmg-prefix.dmg|small.dmg|-s - --prefix org.example.
dmg-flags.dmg|small.dmg|-s - -o kill,hard,runtime
dmg-requirement.dmg|small.dmg|-s - -r='designated => identifier "com.example.x"'
dmg-sha1.dmg|small.dmg|-s - --digest-algorithm=sha1,sha256
dmg-sha384.dmg|small.dmg|-s - --digest-algorithm=sha384
dmg-pagesize.dmg|mid.dmg|-s - --pagesize 4096
dmg-entitlements.dmg|small.dmg|-s - --entitlements ../input/entitlements.plist
dmg-entitlements-forced.dmg|small.dmg|-s - --entitlements ../input/entitlements.plist --force-library-entitlements
dmg-again.dmg|small.dmg|-s - -i first ;; -f -s -
dmg-preserve.dmg|small.dmg|-s - -i keep -o kill ;; -f -s - --preserve-metadata=identifier,flags
dmg-remove.dmg|small.dmg|-s - ;; --remove-signature
dmg-offset.dmg|offset.dmg|-s -
dmg-noext|small.dmg|-s -
cert-resource-dev.bundle|Res.bundle|-s $ID_DEV $CERT
cert-resource-devid.bundle|Res.bundle|-s $ID_DEVID $CERT -o runtime
cert-app-resource.app|AppRes.app|-s $ID_DEVID $CERT --deep
cert-dmg-dev.dmg|small.dmg|-s $ID_DEV $CERT
cert-dmg-devid.dmg|mid.dmg|-s $ID_DEVID $CERT -o runtime
cert-dmg-again.dmg|small.dmg|-s - ;; -f -s $ID_DIST $CERT --digest-algorithm=sha1,sha256
EOF

  local format
  for format in udzo udbz ulfo ulmo udro apfs; do
    echo "hd-$format.dmg|hd-$format.dmg|-s -"
  done

  cat <<'EOF'
hd-again.dmg|hd-udzo.dmg|-s - ;; -f -s - -i com.example.again
cert-hd-devid.dmg|hd-udzo.dmg|-s $ID_DEVID $CERT
hd-encrypted.dmg|hd-encrypted.dmg|-s -
hd-encrypted-again.dmg|hd-encrypted.dmg|-s - ;; -f -s - -i com.example.again
hd-encrypted-remove.dmg|hd-encrypted.dmg|-s - ;; --remove-signature
cert-hd-encrypted.dmg|hd-encrypted.dmg|-s $ID_DEVID $CERT
EOF
}

# Cases that compare signs with this codesign: those with a certificate,
# again with the signing times of Apple's files, and those of the images
# that check makes with hdiutil.
isLater() {
  case $1 in
    cert-*|hd-*) return 0 ;;
  esac
  return 1
}

# Cases with a time-stamp of Apple's service.
isTimestamped() {
  case $1 in
    cert-ts-*) return 0 ;;
  esac
  return 1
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
    [ -z "$identifier" ] ||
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

# An iOS program built with the SDK of CODESIGN_TEST_IOS_CC, or linked
# without libraries.
iosProgram() {
  local name=$1
  shift

  if [ -n "${CODESIGN_TEST_IOS_CC:-}" ]; then
    TMPDIR=$dir "$CODESIGN_TEST_IOS_CC" -miphoneos-version-min=16.0 "$@" \
      -o "$dir/input/$name" "$dir/main.c" || exit 1
  else
    link "$name" arm64-apple-ios16 "$@"
  fi
}

# entitlements <file> <bundle ID> <true|false>: the entitlements of an iOS
# app with get-task-allow.
entitlements() {
  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<plist version="1.0"><dict>' \
    '<key>application-identifier</key>' \
    "<string>TEAM123456.$2</string>" \
    '<key>com.apple.developer.team-identifier</key>' \
    '<string>TEAM123456</string>' \
    "<key>get-task-allow</key><$3/>" \
    '<key>keychain-access-groups</key>' \
    "<array><string>TEAM123456.$2</string></array>" \
    '</dict></plist>' > "$1"
}

profile() {
  python3 -I "$root/../common/tests/scripts/mkprofile.py" \
    --signer "$dir/pki/profile-signing-identity.pem" --team TEAM123456 \
    "$@" || exit 1
}

# The test PKI, the provisioning profiles and the apps of the cases
# "cert-*": a flat iOS app with a framework and an app extension, with
# each kind of profile, and macOS apps with and without a profile.
makeStoreInputs() {
  local in=$dir/input pki=$dir/pki kind copy
  "$root/../common/tests/scripts/mkpki.sh" "$pki" > /dev/null 2>&1 || exit 1

  for kind in development:DEV distribution:DIST iphone-distribution:IPHONE \
              development-ec:EC developer-id:DEVID; do
    printf 'ID_%s=' "${kind#*:}"
    openssl x509 -in "$pki/${kind%:*}.pem" -noout -fingerprint -sha1 |
      sed 's/.*=//; s/://g'
  done > "$dir/identities"

  profile --out "$in/dev.mobileprovision" --app-id com.example.store \
    --certificate "$pki/development.pem" \
    --certificate "$pki/development-ec.pem" \
    --device 00008030-001A2B3C4D5E6F70 --development
  profile --out "$in/dist.mobileprovision" --app-id com.example.store \
    --certificate "$pki/distribution.pem" \
    --certificate "$pki/iphone-distribution.pem"
  profile --out "$in/expired.mobileprovision" --app-id com.example.store \
    --certificate "$pki/distribution.pem" --days -10
  profile --out "$in/mac.provisionprofile" --platform OSX \
    --app-id com.example.macstore --certificate "$pki/distribution.pem"
  echo 'not a profile' > "$in/garbage.mobileprovision"

  entitlements "$in/dev.entitlements" com.example.store true
  entitlements "$in/dist.entitlements" com.example.store false
  entitlements "$in/ext.entitlements" com.example.store.ext false
  entitlements "$in/wrong.entitlements" com.example.other true
  printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<plist version="1.0"><dict>' \
    '<key>com.apple.application-identifier</key>' \
    '<string>TEAM123456.com.example.macstore</string>' \
    '<key>com.apple.developer.team-identifier</key>' \
    '<string>TEAM123456</string>' \
    '<key>com.apple.security.app-sandbox</key><true/>' \
    '</dict></plist>' > "$in/mac.entitlements"

  iosProgram ios-program
  iosProgram ios-extension
  iosProgram ios-inner -dynamiclib \
    -Wl,-install_name,@rpath/Inner.framework/Inner
  plist "$in/Store.app/Info.plist" com.example.store Store APPL
  cp "$in/ios-program" "$in/Store.app/Store"
  echo assets > "$in/Store.app/Assets.car"
  printf 'APPL????' > "$in/Store.app/PkgInfo"
  mkdir -p "$in/Store.app/en.lproj" &&
    echo '"a" = "b";' > "$in/Store.app/en.lproj/Main.strings"
  plist "$in/Store.app/Frameworks/Inner.framework/Info.plist" \
    com.example.store.inner Inner FMWK
  cp "$in/ios-inner" "$in/Store.app/Frameworks/Inner.framework/Inner"
  plist "$in/Store.app/PlugIns/Ext.appex/Info.plist" com.example.store.ext \
    Ext 'XPC!'
  cp "$in/ios-extension" "$in/Store.app/PlugIns/Ext.appex/Ext"

  for copy in Dev:dev Dist:dist Garbage:garbage Expired:expired; do
    cp -R "$in/Store.app" "$in/Store${copy%:*}.app" &&
      cp "$in/${copy#*:}.mobileprovision" \
        "$in/Store${copy%:*}.app/embedded.mobileprovision" || exit 1
  done

  mkdir -p "$in/MacApp.app/Contents/MacOS" \
    "$in/MacApp.app/Contents/Resources"
  plist "$in/MacApp.app/Contents/Info.plist" com.example.macstore MacApp APPL
  cp "$in/macos11" "$in/MacApp.app/Contents/MacOS/MacApp"
  echo resource > "$in/MacApp.app/Contents/Resources/file.txt"
  cp -R "$in/MacApp.app" "$in/MacStore.app" &&
    cp "$in/mac.provisionprofile" \
      "$in/MacStore.app/Contents/embedded.provisionprofile" || exit 1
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

  # Static archives for static frameworks, thin and fat.
  local arch
  for arch in arm64 x86_64; do
    TMPDIR=$dir "$clang" -target $arch-apple-macos11 -c \
      -o "$dir/static-$arch.o" "$dir/main.c" &&
      "$ar" rcs "$in/static-$arch.a" "$dir/static-$arch.o" || exit 1
  done
  "$lipo" -create "$in/static-arm64.a" "$in/static-x86_64.a" \
    -output "$in/static-fat.a" || exit 1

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

  python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1])
from fixtures import dmg
for name, size, offset in (("small", 5000, 0), ("mid", 100000, 0),
                           ("offset", 5000, 1000)):
    with open("%s/%s.dmg" % (sys.argv[2], name), "wb") as f:
        f.write(dmg.build(size, offset))' "$root/tests/scripts" "$in" ||
    exit 1

  makeStoreInputs
  app "$in/App.app" APPL
  app "$in/NoType.app" ""
  framework "$in/Lib.framework" Lib "$in/lib.dylib"
  framework "$in/Static.framework" Static "$in/static-arm64.a"
  framework "$in/StaticFat.framework" StaticFat "$in/static-fat.a"
  plist "$in/Mobile.app/Info.plist" com.example.mobile Mobile APPL
  cp "$in/ios14" "$in/Mobile.app/Mobile"
  echo assets > "$in/Mobile.app/Assets.car"
  plist "$in/Mobile.app/Frameworks/Shallow.framework/Info.plist" \
    com.example.shallow Shallow FMWK
  cp "$in/ios14" "$in/Mobile.app/Frameworks/Shallow.framework/Shallow"
  plist "$in/Res.bundle/Contents/Info.plist" com.example.resources "" BNDL
  mkdir -p "$in/Res.bundle/Contents/Resources/en.lproj" &&
    echo resource > "$in/Res.bundle/Contents/Resources/file.txt" &&
    echo '"a" = "b";' > \
      "$in/Res.bundle/Contents/Resources/en.lproj/Localizable.strings" ||
    exit 1

  # Bundles without code: shallow, without CFBundleIdentifier, a
  # framework, and one in the PlugIns of an app, as macOS apps have them.
  plist "$in/ResShallow.bundle/Info.plist" com.example.shallow "" BNDL
  echo resource > "$in/ResShallow.bundle/file.txt"
  plist "$in/ResNoId.bundle/Contents/Info.plist" "" "" BNDL
  mkdir -p "$in/ResNoId.bundle/Contents/Resources" &&
    echo resource > "$in/ResNoId.bundle/Contents/Resources/file.txt"
  mkdir -p "$in/ResOnly.framework/Versions/A/Resources" &&
    ln -s A "$in/ResOnly.framework/Versions/Current" &&
    ln -s Versions/Current/Resources "$in/ResOnly.framework/Resources" ||
    exit 1
  plist "$in/ResOnly.framework/Versions/A/Resources/Info.plist" \
    com.example.resonly "" FMWK
  cp -R "$in/App.app" "$in/AppRes.app" &&
    cp -R "$in/Res.bundle" "$in/AppRes.app/Contents/PlugIns/" || exit 1

  # Code nested on two levels, for the lines of codesign -vvv: a framework
  # in a framework, an XPC service and a bundle without code.
  local nested=$in/Nested.app/Contents
  local lib=$nested/Frameworks/Lib.framework/Versions/A
  local xpc=$nested/XPCServices/Svc.xpc/Contents
  cp -R "$in/AppRes.app" "$in/Nested.app" || exit 1
  framework "$lib/Frameworks/Sub.framework" Sub "$in/lib.dylib"
  mkdir -p "$xpc/MacOS" || exit 1
  plist "$xpc/Info.plist" com.example.svc Svc 'XPC!'
  cp "$in/macos11" "$xpc/MacOS/Svc" || exit 1
}

# Signs every case whose input exists with codesign $1 into $2, with the
# output and exit status of each command in $2/<name>.log. The cases
# "cert-*" find their identities in the keychain $3. With $4, a directory
# with Apple's files, only the cases of isLater are signed, those
# "cert-*" with the signing time of Apple's file (SOURCE_DATE_EPOCH).
signCases() {
  local codesign=$1 out=$2 keychain=$3 times=${4:-} name input commands
  local command rest
  mkdir -p "$out" || exit 1
  # shellcheck disable=SC1091
  . "$dir/identities" || exit 1
  # shellcheck disable=SC2034 # used by the commands of the cases
  CERT="--keychain $keychain --timestamp=none"
  # Without --timestamp=none: the cases "cert-ts-*" ask Apple's service.
  # shellcheck disable=SC2034
  KEYCHAIN="--keychain $keychain"

  while IFS='|' read -r name input commands; do
    # Apple's time-stamp tokens differ in any case, and have a signing
    # time of their own.
    if [ -n "$times" ] && { ! isLater "$name" || isTimestamped "$name"; }
    then
      continue
    fi

    [ -e "$dir/input/$input" ] || continue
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

      if [ -n "$times" ] && [ "${name#cert-}" != "$name" ]; then
        if ! SOURCE_DATE_EPOCH=$(python3 -I \
               "$root/tests/scripts/signing-time.py" "$times/${command##* }")
        then
          # Code that Apple's codesign signed in extended attributes, such
          # as object files, which this codesign does not sign.
          [ -e "$dir/real" ] || exit 1
          echo "no signing time in Apple's file" >> "$out/$name.log"
          break
        fi
        export SOURCE_DATE_EPOCH
      fi

      (cd "$out" && eval "\"$codesign\" $command") >> "$out/$name.log" 2>&1
      echo "exit $?" >> "$out/$name.log"
      [ -n "$rest" ] || break
    done
  done < "$dir/cases"
}

# What codesign $1 prints for each case in $2, into $3, without the
# directory in "Executable=", without "Signed Time=" and the time of
# "Timestamp=", which Apple's codesign writes in the format of the
# locale. Paths are relative to $2. With $4 set, for the inputs of the
# cases in $2 instead, each once.
# Apple's codesign checks nested code concurrently and prints its lines
# ("--prepared:", "--validated:", from -vvv on) in an order that changes
# from run to run, so they are sorted, bytewise: with the locale, sort(1)
# orders them differently on the Mac and on Linux.
show() {
  local codesign=$1 from=$2 out=$3 name input commands args output real
  mkdir -p "$out" || exit 1

  while IFS='|' read -r name input commands; do
    if [ -n "${4:-}" ]; then
      name=$input
      [ ! -e "$out/$name" ] || continue
    fi

    (
      cd "$from" || exit 1
      real=$(pwd -P)
      for args in -dv -dvvvv '-d -r-' '-d --entitlements -' \
                  '-d --entitlements - --xml' '-v --strict -v' \
                  '-v --strict -vvv' '-v --strict --deep -vvv'; do
        echo "== codesign $args"
        # shellcheck disable=SC2086
        output=$("$codesign" $args "$name" 2>&1; echo "exit $?")
        output=$(printf '%s\n' "$output" | sed "s#$real/##g")
        printf '%s\n' "$output" | grep -E '^--(prepared|validated):' |
          LC_ALL=C sort
        printf '%s\n' "$output" | grep -vE '^--(prepared|validated):'
      done
    ) | sed -e 's#^Executable=.*/\([^/]*\)$#Executable=\1#' \
            -e '/^Signed Time=/d' -e 's/^Timestamp=.*/Timestamp=/' \
            > "$out/$name"
  done < "$dir/cases"
}

isExpected() {
  expected | grep -q "^$1 "
}

prepare() {
  clang=${CODESIGN_TEST_CLANG:+$CODESIGN_TEST_CLANG/}clang
  lipo=${CODESIGN_TEST_CLANG:+$CODESIGN_TEST_CLANG/}llvm-lipo
  ar=${CODESIGN_TEST_CLANG:+$CODESIGN_TEST_CLANG/}llvm-ar

  if [ -e "$dir/input" ]; then
    echo "$dir/input exists; use an empty directory" 1>&2
    exit 1
  fi

  makeInputs
  cases > "$dir/cases"
  signCases "$root/codesign" "$dir/ours" "$dir/pki"
  echo "prepared $dir; copy it to the Mac and run: macos-check.sh check <dir>"
}

# The cases of prepare-real: each entry of $1, with a name without
# spaces, signed again ad hoc and with the Developer ID identity, with
# and without --deep. Those with a certificate are signed again by
# compare with the signing time of Apple's file; nested code signed by
# --deep can have other times.
realCases() {
  local entry name
  for entry in "$1"/*; do
    name=$(basename "$entry" | tr ' ' '_')
    echo "real-$name|$name|-f -s - --timestamp=none"
    echo "real-deep-$name|$name|-f -s - --timestamp=none --deep"
    echo "cert-real-$name|$name|-f -s \$ID_DEVID \$CERT"
    echo "cert-real-deep-$name|$name|-f -s \$ID_DEVID \$CERT --deep"
  done
}

prepareReal() {
  local bundles=${1:-} entry
  if [ -z "$bundles" ] || [ ! -d "$bundles" ]; then
    echo "usage: macos-check.sh prepare-real <dir> <bundles>" 1>&2
    exit 2
  fi
  if [ -e "$dir/input" ]; then
    echo "$dir/input exists; use an empty directory" 1>&2
    exit 1
  fi

  mkdir -p "$dir/input" || exit 1
  touch "$dir/real"
  "$root/../common/tests/scripts/mkpki.sh" "$dir/pki" > /dev/null 2>&1 ||
    exit 1
  printf 'ID_DEVID=' > "$dir/identities"
  openssl x509 -in "$dir/pki/developer-id.pem" -noout -fingerprint -sha1 |
    sed 's/.*=//; s/://g' >> "$dir/identities"

  # tar keeps the symbolic links and hard links of the bundles.
  for entry in "$bundles"/*; do
    (cd "$(dirname "$entry")" && tar cf - "$(basename "$entry")") |
      (cd "$dir/input" && tar xf -) || exit 1
    case $entry in
      *' '*) mv "$dir/input/$(basename "$entry")" \
               "$dir/input/$(basename "$entry" | tr ' ' '_')" || exit 1 ;;
    esac
  done

  realCases "$bundles" > "$dir/cases"
  signCases "$root/codesign" "$dir/ours" "$dir/pki"
  echo "prepared $dir; copy it to the Mac and run: macos-check.sh check <dir>"
}

# The user's keychain search list on one line, the paths in quotes.
searchList() {
  security list-keychains -d user | tr '\n' ' '
}

# Restores the search list $1 (from searchList). "security list-keychains
# -s" cannot set an empty list.
restoreSearchList() {
  case $1 in
    *[!\ ]*) eval "security list-keychains -d user -s $1" ;;
    *) defaults write com.apple.security DLDBSearchList -array ;;
  esac

  echo "keychain search list restored: [$(searchList)]"
}

# Signs the cases with Apple's codesign, with the identities of the test
# PKI in a temporary keychain that is in the search list meanwhile.
signWithApple() {
  local keychain=$dir/check.keychain-db saved kind
  saved=$(searchList)
  echo "keychain search list: [$saved]"
  security delete-keychain "$keychain" 2> /dev/null
  security create-keychain -p test "$keychain" &&
    security set-keychain-settings "$keychain" &&
    security unlock-keychain -p test "$keychain" || exit 1
  # shellcheck disable=SC2064
  trap "security delete-keychain '$keychain'; restoreSearchList '$saved'" \
    EXIT

  for kind in development development-ec distribution iphone-distribution \
              developer-id; do
    [ -e "$dir/pki/$kind.p12" ] || continue
    security import "$dir/pki/$kind.p12" -k "$keychain" -P test -A \
      > /dev/null || exit 1
  done

  # Lets codesign use the keys without asking.
  security set-key-partition-list -S apple-tool:,apple:,codesign: -s \
    -k test "$keychain" > /dev/null || exit 1
  security list-keychains -d user -s "$keychain" || exit 1
  signCases codesign "$dir/apple" "$keychain"
  trap - EXIT
  security delete-keychain "$keychain"
  restoreSearchList "$saved"
}

# Disk images in the UDIF formats of hdiutil and an encrypted one for the
# cases "hd-*" and "cert-hd-*". hdiutil attaches a new image while it copies the folder
# into it, and detaches it again.
makeDiskImages() {
  local src=$dir/hd-src pair
  rm -rf "$src" && mkdir -p "$src/sub" || exit 1
  echo text > "$src/file.txt"
  cp "$dir/input/macos11" "$src/sub/program" || exit 1

  for pair in udzo:UDZO udbz:UDBZ ulfo:ULFO ulmo:ULMO udro:UDRO; do
    rm -f "$dir/input/hd-${pair%:*}.dmg"
    hdiutil create -quiet -srcfolder "$src" -volname Test \
      -format "${pair#*:}" -o "$dir/input/hd-${pair%:*}.dmg" || exit 1
  done

  rm -f "$dir/input/hd-apfs.dmg"
  hdiutil create -quiet -srcfolder "$src" -volname Test -fs APFS \
    -format UDZO -o "$dir/input/hd-apfs.dmg" || exit 1
  rm -f "$dir/input/hd-encrypted.dmg"
  printf test | hdiutil create -quiet -size 1m -layout NONE \
    -encryption AES-256 -stdinpass "$dir/input/hd-encrypted.dmg" || exit 1
  rm -rf "$src"
}

check() {
  local name input commands same=0 differ=0 known=0 failed=0 later=0
  rm -rf "${dir:?}/apple" "${dir:?}/shown" "${dir:?}/shown-input"
  [ -e "$dir/real" ] || makeDiskImages
  signWithApple

  while IFS='|' read -r name input commands; do
    if [ -e "$dir/ours/$name.log" ] &&
       ! diff "$dir/apple/$name.log" "$dir/ours/$name.log" > /dev/null; then
      echo "OUTPUT $name:"
      diff "$dir/apple/$name.log" "$dir/ours/$name.log"
    fi

    if isLater "$name"; then
      # Signed at other times than Apple's or not signed yet: compare
      # signs them.
      later=$((later + 1))
    elif diff -r "$dir/apple/$name" "$dir/ours/$name" > /dev/null 2>&1; then
      same=$((same + 1))
    elif isExpected "$name"; then
      known=$((known + 1))
      echo "EXPECTED $name: $(expected | grep "^$name " | cut -d' ' -f2-)"
    else
      differ=$((differ + 1))
      echo "DIFF $name"
    fi

    # Cases "broken-*" change nested code after signing.
    case $commands in
      *--remove-signature*) continue ;;
    esac
    case $name in
      broken-*) continue ;;
    esac

    isExpected "$name" && [ "${name#cert-}" = "$name" ] && continue
    [ -e "$dir/ours/$name.log" ] || continue

    if grep -q '^exit 0' "$dir/ours/$name.log" &&
       ! (cd "$dir/ours" && codesign -v --strict --deep "$name" 2> /dev/null)
    then
      failed=$((failed + 1))
      echo "FAIL codesign -v --strict --deep: ours/$name"
    fi
  done < "$dir/cases"

  show codesign "$dir/apple" "$dir/shown"
  # The signatures of the copied code, as Apple signed it.
  [ ! -e "$dir/real" ] || show codesign "$dir/input" "$dir/shown-input" input
  echo "identical: $same; expected differences: $known;" \
       "other differences: $differ; for compare: $later;" \
       "ours rejected by Apple: $failed"
  echo "copy $dir back and run: macos-check.sh compare <dir>"
  [ "$differ" -eq 0 ] && [ "$failed" -eq 0 ]
}

compare() {
  local name input commands differ=0 known=0 total=0 same=0 signed=0
  rm -rf "${dir:?}/shown-ours" "${dir:?}/ours-again"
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

  # The signatures of the copied code, as Apple signed it.
  if [ -e "$dir/real" ]; then
    rm -rf "${dir:?}/shown-input-ours"
    show "$root/codesign" "$dir/input" "$dir/shown-input-ours" input

    for name in "$dir"/shown-input/*; do
      name=$(basename "$name")
      if ! diff "$dir/shown-input/$name" "$dir/shown-input-ours/$name" \
           > /dev/null; then
        differ=$((differ + 1))
        echo "DIFF input $name:"
        diff "$dir/shown-input/$name" "$dir/shown-input-ours/$name" |
          head -20
      fi
    done
  fi

  # The cases with a certificate, signed with the times of Apple's, and
  # the images of hdiutil.
  signCases "$root/codesign" "$dir/ours-again" "$dir/pki" "$dir/apple"

  while IFS='|' read -r name input commands; do
    if ! isLater "$name" || isTimestamped "$name"; then
      continue
    fi
    signed=$((signed + 1))

    if diff -r "$dir/apple/$name" "$dir/ours-again/$name" > /dev/null; then
      same=$((same + 1))
    elif isExpected "$name"; then
      known=$((known + 1))
      echo "EXPECTED $name: $(expected | grep "^$name " | cut -d' ' -f2-)"
    else
      differ=$((differ + 1))
      echo "DIFF $name (signed again, with the signing times of Apple's)"
    fi
  done < "$dir/cases"

  echo "signed again: $signed; identical: $same"
  [ "$differ" -eq 0 ]
}

case $mode in
  prepare) prepare ;;
  prepare-real) prepareReal "${3:-}" ;;
  check) check ;;
  compare) compare ;;
  *) echo "usage: macos-check.sh prepare|check|compare <dir>" \
          "| prepare-real <dir> <bundles>" 1>&2; exit 2 ;;
esac
