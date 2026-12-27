#!/bin/sh
#
# Checks the scripts that make liblzma, libdeflate, libbz2 and the LZFSE
# library available:
#
#   - fetch.sh: a tarball with the right SHA-256 is unpacked and
#     one with a wrong SHA-256 is refused, with a system checksum tool and
#     with common/tools/shasum.cpp (OWN_SHASUM=1, and a PATH without sha256sum,
#     shasum and sha256); *_SOURCE=<tarball> works offline; a PATH without
#     curl, wget, fetch and ftp gives a clear message
#   - apple-roots/fetch-roots.sh: a certificate with the pinned SHA-256 is
#     turned into apple-roots.inc, which is not written again without a
#     change; a wrong SHA-256, a malformed manifest, a URL that is not
#     Apple's and a missing file that cannot be downloaded stop it; the
#     weekly comparison with the published file (with a fake curl): due, not
#     due, forced, other bytes and a failed download, which only warns when
#     the file is there, a future cache time
#   - common/tools/shasum.cpp gives the digests of Python's hashlib
#   - system-probe.sh: each failure mode of the system libraries
#     (a missing header, a missing library, a header that does not match the
#     library, a library that gives other bytes or wrong data) is found, so
#     that SYSTEM_*=auto falls back to the pinned version and SYSTEM_*=1
#     stops the build. The libraries that this machine has are probed as
#     they are, and the result must be a pass.
#
# Usage: check-third-party.sh
#   CXX=...   the compiler (default: clang++, else g++)
#
# It downloads the four tarballs into */download/ if they are
# not there yet, and needs Python 3 and GNU make (gmake). It is not part of
# tests/run.sh. The exit status is 1 if a check fails.

set -u

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
repo=$(cd "$here/../../.." && pwd)
third=$here
work=$(mktemp -d "${TMPDIR:-/tmp}/osxcross-tools-third-party.XXXXXX") || exit 1
failed=0
checks=0

trap 'rm -rf "$work"' EXIT HUP INT TERM

: "${CXX:=$(command -v clang++ || command -v g++)}"
make=$(command -v gmake || command -v make)

pass() {
  checks=$((checks + 1))
}

bad() {
  checks=$((checks + 1))
  failed=$((failed + 1))
  echo "FAIL: $*"
}

# expect_ok <what> <command...>
expect_ok() {
  what=$1
  shift

  if "$@" > "$work/out" 2>&1; then
    pass
  else
    bad "$what"
    sed 's/^/    /' "$work/out"
  fi
}

# expect_fail <what> <text in the message> <command...>
expect_fail() {
  what=$1
  text=$2
  shift 2

  if "$@" > "$work/out" 2>&1; then
    bad "$what: the command passed"
  elif grep -q -F -- "$text" "$work/out"; then
    pass
  else
    bad "$what: the message does not say \"$text\""
    sed 's/^/    /' "$work/out"
  fi
}

# --- the tarballs
for lib in xz libdeflate bzip2 lzfse; do
  sh "$third/fetch.sh" "$lib" "$third/$lib/download" "$work/warm-$lib" ||
    { echo "cannot make the $lib tarball available"; exit 1; }
done

tarball() {
  case $1 in
    xz) echo "$third/xz/download/xz-5.8.5.tar.gz" ;;
    libdeflate) echo "$third/libdeflate/download/libdeflate-1.27.tar.gz" ;;
    bzip2) echo "$third/bzip2/download/bzip2-1.0.8.tar.gz" ;;
    lzfse) echo "$third/lzfse/download/lzfse-1.0.tar.gz" ;;
  esac
}

# A PATH of symbolic links to all the programs in /usr/bin and /bin except
# the ones that are named in the arguments, so that a tool is missing.
pathWithout() {
  dir=$work/path-$1
  shift
  mkdir -p "$dir"

  for program in /usr/bin/* /bin/*; do
    name=${program##*/}
    skip=
    for missing in "$@"; do
      [ "$name" = "$missing" ] && skip=1
    done

    [ -z "$skip" ] && [ ! -L "$dir/$name" ] && ln -s "$program" "$dir/$name"
  done

  echo "$dir"
}

# A copy of a tarball with one byte more, which has another SHA-256.
cp "$(tarball xz)" "$work/bad.tar.gz"
printf 'x' >> "$work/bad.tar.gz"

# Simulate a failed primary download, including a partial file.
mkdir "$work/bin"
cat > "$work/bin/curl" <<'EOF'
#!/bin/sh
case "$4" in
  https://deb.debian.org/debian/pool/main/l/lzfse/lzfse_1.0.orig.tar.gz)
    echo partial > "$3"
    exit 1 ;;
  https://snapshot.debian.org/file/40f156053e34e8725f052d2d1590b6abd318f899)
    [ "$(cat "$3")" = partial ] || exit 1
    cp "$ARCHIVE" "$3" ;;
  *) exit 1 ;;
esac
EOF
chmod +x "$work/bin/curl"
expect_ok "fallback download" env PATH="$work/bin:$PATH" LZFSE_SOURCE= \
  ARCHIVE="$(tarball lzfse)" sh "$third/fetch.sh" lzfse "$work/urls" \
  "$work/fallback"
[ -f "$work/fallback/.fetched" ] && pass || bad "fallback not extracted"
expect_fail "wrong fallback hash" "expected" env PATH="$work/bin:$PATH" \
  LZFSE_SOURCE= ARCHIVE="$work/bad.tar.gz" sh "$third/fetch.sh" lzfse \
  "$work/bad-urls" "$work/bad-fallback"
[ -d "$work/bad-fallback" ] && bad "extracted corrupt fallback"

# --- fetch.sh, with a system checksum tool and with ours
for own in 0 1; do
  for lib in xz libdeflate bzip2 lzfse; do
    upper=$(echo "$lib" | tr 'a-z' 'A-Z')
    dest=$work/dest-$lib-$own
    rm -rf "$dest"
    expect_ok "$lib: right hash (OWN_SHASUM=$own)" \
      env OWN_SHASUM=$own HOST_CXX="$CXX" "${upper}_SOURCE=$(tarball "$lib")" \
      sh "$third/fetch.sh" "$lib" "$work/dl" "$dest"
    [ -f "$dest/.fetched" ] && pass || bad "$lib: nothing unpacked"
    rm -rf "$dest"
    expect_fail "$lib: wrong hash (OWN_SHASUM=$own)" "expected" \
      env OWN_SHASUM=$own HOST_CXX="$CXX" "${upper}_SOURCE=$work/bad.tar.gz" \
      sh "$third/fetch.sh" "$lib" "$work/dl" "$dest"
    [ -d "$dest" ] && bad "$lib: unpacked a tarball with a wrong hash"
  done
done

# --- no checksum tool at all: ours is built
noSha=$(pathWithout nosha sha256sum shasum sha256 sha1sum sha384sum)
rm -rf "$third/download"
dest=$work/dest-nosha
expect_ok "no system checksum tool: right hash" \
  env PATH="$noSha" HOST_CXX="$CXX" XZ_SOURCE="$(tarball xz)" \
  sh "$third/fetch.sh" xz "$work/dl" "$dest"
[ -x "$third/download/shasum" ] && pass ||
  bad "no system checksum tool: shasum was not built"
rm -rf "$dest"
expect_fail "no system checksum tool: wrong hash" "expected" \
  env PATH="$noSha" HOST_CXX="$CXX" XZ_SOURCE="$work/bad.tar.gz" \
  sh "$third/fetch.sh" xz "$work/dl" "$dest"
rm -rf "$dest"
expect_fail "no system checksum tool, no compiler" "cannot build the checksum tool" \
  env PATH="$noSha" HOST_CXX=no-such-compiler XZ_SOURCE="$(tarball xz)" \
  OWN_SHASUM=1 sh "$third/fetch.sh" xz "$work/dl" "$dest"
rm -rf "$third/download"

# --- no download tool
noGet=$(pathWithout noget curl wget fetch ftp)
expect_fail "no download tool" "none of curl, wget, fetch and ftp found" \
  env PATH="$noGet" sh "$third/fetch.sh" xz "$work/empty-dl" "$work/dest-noget"

# --- the Apple root certificates, with a synthetic file and manifest
roots=$third/apple-roots/fetch-roots.sh
mkdir -p "$work/roots-dl"
printf 'not a certificate' > "$work/roots-dl/Test.cer"
rootSum=$(python3 -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$work/roots-dl/Test.cer")
tab=$(printf '\t')
nowIso=$(date -u +%Y-%m-%dT%H:%M:%SZ)
rootLine="Test.cer${tab}https://www.apple.com/test/Test.cer${tab}$rootSum${tab}$nowIso"
printf '# comment\n%s\n' "$rootLine" > "$work/roots.txt"

expect_ok "apple-roots: pinned file" env APPLE_ROOTS_MANIFEST="$work/roots.txt" \
  sh "$roots" "$work/roots-dl" \
  "$work/roots-out"
if grep -q -F '0x6e, 0x6f, 0x74, 0x20' "$work/roots-out/apple-roots.inc" &&
   grep -q -F '{"Test.cer", AppleRoot0, sizeof(AppleRoot0)}' \
     "$work/roots-out/apple-roots.inc"; then
  pass
else
  bad "apple-roots: the bytes or the table are not in apple-roots.inc"
fi

expect_ok "apple-roots: intermediates" env \
  APPLE_ROOTS_MANIFEST="$work/roots.txt" \
  APPLE_ROOTS_INTERMEDIATES="$work/roots.txt" \
  sh "$roots" "$work/roots-dl" \
  "$work/roots-out"
if grep -q -F '{"Test.cer", AppleIntermediate0, sizeof(AppleIntermediate0)}' \
     "$work/roots-out/apple-intermediates.inc"; then
  pass
else
  bad "apple-roots: the table is not in apple-intermediates.inc"
fi

touch "$work/roots-mark"
sleep 1
expect_ok "apple-roots: second run" env APPLE_ROOTS_MANIFEST="$work/roots.txt" \
  sh "$roots" "$work/roots-dl" \
  "$work/roots-out"
if [ -n "$(find "$work/roots-out/apple-roots.inc" -newer "$work/roots-mark")" ]; then
  bad "apple-roots: apple-roots.inc was written again without a change"
else
  pass
fi

printf 'changed' > "$work/roots-dl/Test.cer"
expect_fail "apple-roots: wrong SHA-256" "the manifest pins $rootSum" \
  env APPLE_ROOTS_MANIFEST="$work/roots.txt" \
  sh "$roots" "$work/roots-dl" \
  "$work/roots-out"
printf '%s\n' "Test.cer${tab}http://www.apple.com/Test.cer${tab}$rootSum${tab}2026-01-01T00:00:00Z" \
  > "$work/roots-http.txt"
expect_fail "apple-roots: plain HTTP" "not an Apple HTTPS URL" \
  env APPLE_ROOTS_MANIFEST="$work/roots-http.txt" sh "$roots" \
  "$work/roots-dl" "$work/roots-out"
printf '%s\n' "Test.cer${tab}https://www.apple.com/Test.cer${tab}$rootSum" \
  > "$work/roots-short.txt"
expect_fail "apple-roots: three fields" "invalid" \
  env APPLE_ROOTS_MANIFEST="$work/roots-short.txt" sh "$roots" \
  "$work/roots-dl" "$work/roots-out"
printf '# only a comment\n' > "$work/roots-none.txt"
expect_fail "apple-roots: no certificates" "no certificates" \
  env APPLE_ROOTS_MANIFEST="$work/roots-none.txt" sh "$roots" \
  "$work/roots-dl" "$work/roots-out"

# --- the weekly comparison with Apple's file, through a fake curl that
# copies $FAKE_CERT and counts its calls in $work/curl-calls
mkdir -p "$work/fakebin"
cat > "$work/fakebin/curl" <<'FAKE'
#!/bin/sh
echo x >> "$FAKE_CALLS"
[ -z "${FAKE_FAIL:-}" ] || exit 22
while [ $# -gt 0 ]; do
  if [ "$1" = -o ]; then cp "$FAKE_CERT" "$2"; exit 0; fi
  shift
done
exit 2
FAKE
chmod +x "$work/fakebin/curl"
mkdir -p "$work/roots-wk"
printf 'not a certificate' > "$work/roots-wk/Test.cer"
printf 'not a certificate' > "$work/roots-same.cer"
printf 'another file' > "$work/roots-other.cer"
printf '%s\n' "Test.cer${tab}https://www.apple.com/test/Test.cer${tab}$rootSum${tab}2026-01-01T00:00:00Z" \
  > "$work/roots-old.txt"
calls=$work/curl-calls
weekly() {
  env PATH="$work/fakebin:$PATH" FAKE_CALLS="$calls" \
    "$@" sh "$roots" "$work/roots-wk" "$work/roots-wk-out"
}
count() {
  if [ -f "$calls" ]; then wc -l < "$calls" | tr -d ' '; else echo 0; fi
}

rm -f "$calls"
expect_ok "apple-roots: weekly check due" weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" \
  FAKE_CERT="$work/roots-same.cer"
if [ "$(count)" = 1 ] && [ -f "$work/roots-wk/Test.cer.checked" ]; then pass; else
  bad "apple-roots: the due check did not download once and record it"; fi
expect_ok "apple-roots: weekly check not due" weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" \
  FAKE_CERT="$work/roots-same.cer"
[ "$(count)" = 1 ] && pass || bad "apple-roots: a fresh check downloaded again"
expect_ok "apple-roots: UPDATE_CERTS=1" weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" \
  FAKE_CERT="$work/roots-same.cer" UPDATE_CERTS=1
[ "$(count)" = 2 ] && pass || bad "apple-roots: UPDATE_CERTS=1 did not download"

echo 99999999999 > "$work/roots-wk/Test.cer.checked"
expect_ok "apple-roots: future cache time" weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" \
  FAKE_CERT="$work/roots-same.cer"
[ "$(count)" = 3 ] && pass || bad "apple-roots: a future cache time suppressed the check"

rm -f "$work/roots-wk/Test.cer.checked"
expect_ok "apple-roots: other bytes warn" weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" \
  FAKE_CERT="$work/roots-other.cer"
grep -q -F "now has SHA-256" "$work/out" && pass ||
  bad "apple-roots: no warning for other bytes"
[ ! -f "$work/roots-wk/Test.cer.checked" ] && pass ||
  bad "apple-roots: a mismatch was recorded as a successful check"
expect_fail "apple-roots: other bytes with UPDATE_CERTS=1" "now has SHA-256" \
  weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" FAKE_CERT="$work/roots-other.cer" \
  UPDATE_CERTS=1
expect_ok "apple-roots: failed download warns" weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" \
  FAKE_CERT="$work/roots-same.cer" FAKE_FAIL=1
grep -q -F "cannot download" "$work/out" && pass ||
  bad "apple-roots: no warning for a failed download"
expect_fail "apple-roots: failed download with UPDATE_CERTS=1" "cannot download" \
  weekly APPLE_ROOTS_MANIFEST="$work/roots-old.txt" FAKE_CERT="$work/roots-same.cer" \
  FAKE_FAIL=1 UPDATE_CERTS=1
# A first build has no file to fall back to.
expect_fail "apple-roots: missing file, no network" "download of" \
  env PATH="$work/fakebin:$PATH" FAKE_CALLS="$calls" FAKE_FAIL=1 \
  APPLE_ROOTS_MANIFEST="$work/roots-old.txt" sh "$roots" "$work/roots-none" \
  "$work/roots-wk-out"

# Without a download tool: the weekly comparison warns, a first build stops.
noGetRoots=$(pathWithout noget-roots curl wget fetch ftp)
[ -e "$noGetRoots/awk" ] || ln -s "$(command -v awk)" "$noGetRoots/awk"
rm -f "$work/roots-wk/Test.cer.checked"
expect_ok "apple-roots: weekly check without a download tool" weekly \
  PATH="$noGetRoots" APPLE_ROOTS_MANIFEST="$work/roots-old.txt"
grep -q -F "cannot download" "$work/out" && pass ||
  bad "apple-roots: no warning without a download tool"
expect_fail "apple-roots: no download tool" \
  "and save it as $work/roots-none/Test.cer" env PATH="$noGetRoots" \
  APPLE_ROOTS_MANIFEST="$work/roots-old.txt" sh "$roots" "$work/roots-none" \
  "$work/roots-wk-out"

# A second build downloads the same certificate while the first one does.
mkdir -p "$work/twobin"
cat > "$work/twobin/curl" <<'FAKE'
#!/bin/sh
# curl -fsSL -o <file> <url>
cp "$FAKE_CERT" "$3"
if [ -z "${FAKE_SECOND:-}" ]; then
  FAKE_SECOND=1 sh "$ROOTS" "$ROOTS_DIR" "$ROOTS_DIR-out2"
fi
FAKE
chmod +x "$work/twobin/curl"
expect_ok "apple-roots: two first builds at the same time" env \
  PATH="$work/twobin:$PATH" ROOTS="$roots" ROOTS_DIR="$work/roots-two" \
  FAKE_CERT="$work/roots-same.cer" APPLE_ROOTS_MANIFEST="$work/roots.txt" \
  sh "$roots" "$work/roots-two" "$work/roots-two-out"
[ -z "$(find "$work/roots-two" -name '*.part*')" ] && pass ||
  bad "apple-roots: a partial download stayed"

# od fails after a part of the certificate.
mkdir -p "$work/odbin"
cat > "$work/odbin/od" <<'FAKE'
#!/bin/sh
echo ' 6e'
exit 1
FAKE
chmod +x "$work/odbin/od"
cp "$work/roots-two-out/apple-roots.inc" "$work/inc-before"
expect_fail "apple-roots: od fails" "cannot read" env PATH="$work/odbin:$PATH" \
  APPLE_ROOTS_MANIFEST="$work/roots.txt" sh "$roots" "$work/roots-two" \
  "$work/roots-two-out"
cmp -s "$work/inc-before" "$work/roots-two-out/apple-roots.inc" && pass ||
  bad "apple-roots: a failed od changed apple-roots.inc"

# --- the checksum tool against Python
mkdir -p "$work/sha"
OWN_SHASUM=1 HOST_CXX=$CXX sh "$third/fetch.sh" xz "$work/dl" \
  "$work/dest-sha-2" > /dev/null 2>&1
tool=$third/download/shasum
head -c 100000 /dev/urandom > "$work/sha/random"
: > "$work/sha/empty"
printf abc > "$work/sha/abc"
(cd "$work/sha" && python3 -I - "$tool" <<'PY'
import hashlib, subprocess, sys
tool = sys.argv[1]
bad = 0
for name in ("random", "empty", "abc"):
    data = open(name, "rb").read()
    for option, algo in (("1", "sha1"), ("256", "sha256"), ("384", "sha384")):
        for form in (["-a", option], ["-a" + option]):
            out = subprocess.check_output([tool] + form + [name]).decode()
            want = "%s  %s\n" % (hashlib.new(algo, data).hexdigest(), name)
            if out != want:
                print("shasum %s %s: %r, expected %r" % (form, name, out, want))
                bad = 1
out = subprocess.check_output([tool, "random"]).decode()
if out != "%s  random\n" % hashlib.sha256(open("random", "rb").read()).hexdigest():
    print("shasum without -a: %r" % out)
    bad = 1
out = subprocess.run([tool, "-"], stdin=open("abc", "rb"),
                     stdout=subprocess.PIPE).stdout.decode()
if out != "%s  -\n" % hashlib.sha256(b"abc").hexdigest():
    print("shasum -: %r" % out)
    bad = 1
if subprocess.call([tool, "no-such-file"], stderr=subprocess.DEVNULL) != 1:
    print("shasum of a missing file does not fail")
    bad = 1
if subprocess.call([tool, "-a", "512", "abc"], stderr=subprocess.DEVNULL) != 2:
    print("shasum -a 512 is not refused")
    bad = 1
if subprocess.call([tool], stderr=subprocess.DEVNULL) != 2:
    print("shasum without a file is not refused")
    bad = 1
sys.exit(bad)
PY
) > "$work/out" 2>&1 && pass || { bad "shasum against hashlib"; cat "$work/out"; }
rm -rf "$third/download"

# --- the probe
probeDir=$work/probe
mkdir -p "$probeDir/fake"

# probe <library> <fake header dir> [libs]: prints "1 ..." or "0 ..."
probe() {
  lib=$1
  fake=$2
  libs=${3-}

  case $lib in
    xz) pc=liblzma; defaultLibs=-llzma ;;
    libdeflate) pc=libdeflate; defaultLibs=-ldeflate ;;
    bzip2) pc=bzip2; defaultLibs=-lbz2 ;;
    lzfse) pc=lzfse; defaultLibs=-llzfse ;;
  esac

  cflags=$(pkg-config --cflags $pc 2>/dev/null)
  [ -n "$libs" ] || libs=$(pkg-config --libs $pc 2>/dev/null)
  [ -n "$libs" ] || libs=$defaultLibs
  [ -z "$fake" ] || cflags="-I$fake $cflags"
  # A new object directory for each call: the result is kept otherwise.
  n=$((${n:-0} + 1))

  XG_LIB=$lib XG_ROOT=$root XG_OBJ="$probeDir/obj$n" XG_CXX="$CXX" \
    XG_CXXFLAGS="-O2 -pthread" XG_LDFLAGS= XG_CFLAGS="$cflags" \
    XG_LIBS="$libs" sh "$third/system-probe.sh" 2>/dev/null
}

# expect_probe <what> <expected first word and text> <library> <fake> [libs]
expect_probe() {
  what=$1
  want=$2
  shift 2
  got=$(probe "$@")

  case $got in
    "$want"*) pass ;;
    *) bad "probe, $what: expected \"$want...\", got \"$got\"" ;;
  esac
}

# The libraries of this machine, as they are.
have() {
  printf '#include <%s>\n' "$1" | "$CXX" -E -x c++ - >/dev/null 2>&1
}

have lzma.h && expect_probe "system liblzma" "1 liblzma" xz ""
have libdeflate.h && expect_probe "system libdeflate" "1 libdeflate" libdeflate ""
have bzlib.h && expect_probe "system libbz2" "1 libbz2" bzip2 ""
have lzfse.h && expect_probe "system liblzfse" "1 liblzfse" lzfse ""

# A header that is not there.
for entry in xz:lzma.h libdeflate:libdeflate.h bzip2:bzlib.h lzfse:lzfse.h; do
  lib=${entry%%:*}
  header=${entry#*:}
  mkdir -p "$probeDir/fake-$lib"
  printf '#error no such header\n' > "$probeDir/fake-$lib/$header"
  expect_probe "$lib: header does not compile" "0 cannot compile" "$lib" \
    "$probeDir/fake-$lib"
  # The test of a library that is not installed stops at the header.
  have "$header" && expect_probe "$lib: library does not link" \
    "0 cannot link" "$lib" "" -losxcross-tools-no-such-library
done

# A header that reports another version than the library.
if have lzma.h; then
  mkdir -p "$probeDir/fake-version"
  cat > "$probeDir/fake-version/lzma.h" <<'EOF'
#include_next <lzma.h>
#undef LZMA_VERSION
#define LZMA_VERSION 50000000U
EOF
  expect_probe "xz: header and library differ" "0 the test fails: the header is" \
    xz "$probeDir/fake-version"

  # A preset that gives other bytes.
  mkdir -p "$probeDir/fake-bytes-xz"
  cat > "$probeDir/fake-bytes-xz/lzma.h" <<'EOF'
#include_next <lzma.h>
#define lzma_lzma_preset(options, preset) \
  (lzma_lzma_preset)((options), (preset) == 6 ? 3 : (preset))
EOF
  expect_probe "xz: other bytes" "0 the test fails: the blocks at level 6" \
    xz "$probeDir/fake-bytes-xz"

  # A decoder that fails.
  mkdir -p "$probeDir/fake-decode-xz"
  cat > "$probeDir/fake-decode-xz/lzma.h" <<'EOF'
#include_next <lzma.h>
#define lzma_code(stream, action) LZMA_DATA_ERROR
EOF
  expect_probe "xz: wrong data" "0 the test fails" xz "$probeDir/fake-decode-xz"
fi

if have libdeflate.h; then
  mkdir -p "$probeDir/fake-bytes-ld"
  cat > "$probeDir/fake-bytes-ld/libdeflate.h" <<'EOF'
#include_next <libdeflate.h>
#define libdeflate_alloc_compressor(level) \
  (libdeflate_alloc_compressor)((level) == 6 ? 5 : (level))
EOF
  expect_probe "libdeflate: other bytes" \
    "0 the test fails: the members at level 6" libdeflate \
    "$probeDir/fake-bytes-ld"

  mkdir -p "$probeDir/fake-decode-ld"
  cat > "$probeDir/fake-decode-ld/libdeflate.h" <<'EOF'
#include_next <libdeflate.h>
#define libdeflate_deflate_decompress_ex(a, b, c, d, e, f, g) \
  LIBDEFLATE_BAD_DATA
EOF
  expect_probe "libdeflate: wrong data" "0 the test fails" libdeflate \
    "$probeDir/fake-decode-ld"
fi

if have bzlib.h; then
  mkdir -p "$probeDir/fake-decode-bz"
  cat > "$probeDir/fake-decode-bz/bzlib.h" <<'EOF'
#include_next <bzlib.h>
#define BZ2_bzDecompress(stream) BZ_DATA_ERROR
EOF
  expect_probe "bzip2: wrong data" "0 the test fails" bzip2 \
    "$probeDir/fake-decode-bz"
fi

# --- the probe in make: auto falls back, 1 stops
mk() {
  "$make" -C "$repo/xc-sdk-gen" -n --no-print-directory \
    COMMON_LIB_OBJ="$probeDir/mk-obj" CXX="$CXX" "$@"
}

if have lzma.h; then
  expect_ok "make: SYSTEM_LZMA=auto falls back" \
    mk SYSTEM_LZMA=auto SYSTEM_LZMA_LIBS=-losxcross-tools-no-such-library \
       SYSTEM_LIBDEFLATE=0 SYSTEM_BZIP2=0
  grep -q "xz: building 5.8.5 from source, the system library cannot be used" \
    "$work/out" && pass || bad "make: auto does not say that it falls back"
  expect_fail "make: SYSTEM_LZMA=1 stops" "the system library cannot be used" \
    mk SYSTEM_LZMA=1 SYSTEM_LZMA_LIBS=-losxcross-tools-no-such-library \
       SYSTEM_LIBDEFLATE=0 SYSTEM_BZIP2=0
  expect_ok "make: SYSTEM_LZMA=auto uses the system library" \
    mk SYSTEM_LZMA=auto SYSTEM_LIBDEFLATE=0 SYSTEM_BZIP2=0
  grep -q "xz: using the system library, liblzma" "$work/out" && pass ||
    bad "make: auto does not say that it uses the system library"
fi

expect_fail "make: SYSTEM_BZIP2=maybe" "must be auto, 1 or 0" \
  mk SYSTEM_BZIP2=maybe
expect_fail "make: LZFSE=maybe" "LZFSE must be 0 or 1" mk LZFSE=maybe
expect_fail "make: SYSTEM_LZFSE=maybe" "must be auto, 1 or 0" \
  mk LZFSE=1 SYSTEM_LZFSE=maybe
# The system library is not there (or is used): the pinned version is built or
# the system one is stopped on, both with a message.
expect_ok "make: LZFSE=1 builds or uses a library" \
  mk LZFSE=1 SYSTEM_LZMA=0 SYSTEM_LIBDEFLATE=0 SYSTEM_BZIP2=0
grep -q "lzfse: " "$work/out" && pass || bad "make: LZFSE=1 does not say which library"
expect_fail "make: SYSTEM_LZFSE=1 stops without the library" \
  "the system library cannot be used" \
  mk LZFSE=1 SYSTEM_LZFSE=1 SYSTEM_LZFSE_LIBS=-losxcross-tools-no-such-library \
     SYSTEM_LZMA=0 SYSTEM_LIBDEFLATE=0 SYSTEM_BZIP2=0

echo "$checks checks, $failed failed"
[ "$failed" -eq 0 ]
