#!/usr/bin/env bash
#
# Compares osxcross-tools productsign and pkgutil with Apple's. Not part of
# tests/run.sh: two of the steps need a Mac.
#
#   macos-check.sh input <dir>     (macOS) builds the unsigned packages
#                                  <dir>/input/{rich,prod}.pkg with
#                                  pkgbuild and productbuild: scripts, a
#                                  symbolic link, a hard link, an empty file
#   macos-check.sh prepare <dir>   (Linux) writes two test PKIs (the second
#                                  is not trusted), signs the inputs with
#                                  this productsign into <dir>/ours (with and
#                                  without time-stamp, both installer
#                                  identities, the untrusted PKI) and makes
#                                  damaged copies
#   macos-check.sh check <dir>     (macOS) records the output of Apple's
#                                  pkgutil --check-signature, --payload-files
#                                  and --bom, and the trees of --expand and
#                                  --expand-full, for the files in <dir>/ours
#                                  and <dir>/input in <dir>/apple
#   macos-check.sh compare <dir>   (Linux) runs this pkgutil on the same
#                                  files and compares everything with
#                                  <dir>/apple; the trees are compared by
#                                  names, modes, types and contents (hard
#                                  link counts differ and are not compared)
#
# The trust: the root of the first PKI (<dir>/pki/root.pem; an existing
# directory is kept, so that the root can be trusted before prepare) must be trusted
# by macOS for the system or the user, for example with the Keychain Access
# application or `security add-trusted-cert` in a session with a user
# interface. This script changes no trust settings. compare names the same
# root in OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS. The time-stamped packages
# need the network (Apple's time-stamp authority).
#
# Copy <dir> to the Mac and back with tar. The Mac steps run with the bash 3.2
# or the zsh of macOS; they use no associative arrays.

set -u

mode=${1:-}
dir=${2:-}

if [ -z "$mode" ] || [ -z "$dir" ]; then
  echo "usage: macos-check.sh input|prepare|check|compare <dir>" 1>&2
  exit 2
fi

root=$(cd "$(dirname "$0")/../../.." 2>/dev/null && pwd) || root=
mkdir -p "$dir"
dir=$(cd "$dir" && pwd)
bad=0

fail() {
  echo "DIFF $*"
  bad=$((bad + 1))
}

case $mode in
input)
  mkdir -p "$dir/input" && cd "$dir/input" || exit 1
  rm -rf rt sc rich.pkg prod.pkg
  mkdir -p rt/usr/local/bin rt/usr/local/share/d rt/usr/local/share/emptydir \
    rt/Applications sc
  printf 'hi\n' > rt/usr/local/bin/hello
  chmod 755 rt/usr/local/bin/hello
  ln -s hello rt/usr/local/bin/link
  printf '12345' > rt/usr/local/share/d/file.txt
  ln rt/usr/local/share/d/file.txt rt/usr/local/share/d/hard
  : > rt/usr/local/share/d/empty
  printf '#!/bin/sh\nexit 0\n' > sc/postinstall
  chmod 755 sc/postinstall
  printf '#!/bin/sh\n' > sc/preinstall
  chmod 700 sc/preinstall
  /usr/bin/pkgbuild --root rt --identifier com.example.rich --version 1 \
    --install-location / --scripts sc rich.pkg > /dev/null || exit 1
  /usr/bin/productbuild --package rich.pkg prod.pkg > /dev/null || exit 1
  rm -rf rt sc
  ;;
prepare)
  productsign="$root/productsign/productsign"
  [ -x "$productsign" ] || { echo "make -C productsign first" 1>&2; exit 1; }
  rm -rf "$dir/pki-untrusted" "$dir/ours"
  # An existing <dir>/pki is kept: its root is the one that the Mac trusts.
  [ -f "$dir/pki/root.pem" ] ||
    bash "$root/common/tests/scripts/mkpki.sh" "$dir/pki" > /dev/null 2>&1 ||
    exit 1
  bash "$root/common/tests/scripts/mkpki.sh" "$dir/pki-untrusted" \
    > /dev/null 2>&1 || exit 1
  mkdir -p "$dir/ours"

  for input in rich prod; do
    in="$dir/input/$input.pkg"
    "$productsign" --keychain "$dir/pki" --sign "Developer ID Installer" \
      --timestamp=none "$in" "$dir/ours/$input-devid.pkg" 2> /dev/null || exit 1
    "$productsign" --keychain "$dir/pki" --sign "3rd Party Mac Developer Installer" \
      --timestamp=none "$in" "$dir/ours/$input-mas.pkg" 2> /dev/null || exit 1
    "$productsign" --keychain "$dir/pki" --sign "Developer ID Installer" \
      "$in" "$dir/ours/$input-ts.pkg" 2> /dev/null || exit 1
    "$productsign" --keychain "$dir/pki-untrusted" --sign "Developer ID Installer" \
      --timestamp=none "$in" "$dir/ours/$input-untrusted.pkg" 2> /dev/null || exit 1
  done

  python3 - "$dir/ours" <<'PY' || exit 1
import struct, sys
out = sys.argv[1]
d = bytearray(open(out + '/rich-devid.pkg', 'rb').read())
_, hs, v, tl, tu, a = struct.unpack('>4sHHQQI', bytes(d[:28]))
heap = hs + tl
for name, pos in (('cms', heap + 276 + 200), ('member', len(d) - 3)):
    bad = bytearray(d)
    bad[pos] ^= 1
    open('%s/rich-bad-%s.pkg' % (out, name), 'wb').write(bad)
PY
  ;;
check)
  rm -rf "$dir/apple"
  mkdir -p "$dir/apple/trees"
  for f in "$dir"/ours/*.pkg "$dir"/input/*.pkg; do
    b=$(basename "$f")
    /usr/sbin/pkgutil --check-signature "$f" > "$dir/apple/$b.sig" 2>&1
    echo $? >> "$dir/apple/$b.sig"
    /usr/sbin/pkgutil --payload-files "$f" > "$dir/apple/$b.payload" 2>&1
    echo $? >> "$dir/apple/$b.payload"
  done
  for f in "$dir"/input/*.pkg "$dir"/ours/rich-devid.pkg; do
    b=$(basename "$f")
    /usr/sbin/pkgutil --expand "$f" "$dir/apple/trees/$b.expand" || echo "expand failed $b"
    /usr/sbin/pkgutil --expand-full "$f" "$dir/apple/trees/$b.full" || echo "expand-full failed $b"
    /usr/sbin/pkgutil --bom "$f" | tail -1 | xargs cat > "$dir/apple/$b.bom"
    rm -rf /tmp/"$b".boms.*
  done
  ;;
compare)
  pkgutil="$root/pkgutil/pkgutil"
  [ -x "$pkgutil" ] || { echo "make -C pkgutil first" 1>&2; exit 1; }
  export OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS="$dir/pki/root.pem"
  work=$(mktemp -d)
  trap 'rm -rf "$work"' EXIT
  n=0

  for f in "$dir"/ours/*.pkg "$dir"/input/*.pkg; do
    b=$(basename "$f")
    n=$((n + 1))
    # pkgutil of Apple does not check the RSA signature, so the cases with a
    # damaged one are not made; the cases here are the same for both.
    { "$pkgutil" --check-signature "$f" 2>&1; echo $?; } > "$work/sig"
    cmp -s "$work/sig" "$dir/apple/$b.sig" || fail "$b --check-signature"
    { "$pkgutil" --payload-files "$f" 2>&1; echo $?; } > "$work/payload"
    cmp -s "$work/payload" "$dir/apple/$b.payload" || fail "$b --payload-files"
  done

  for f in "$dir"/input/*.pkg "$dir"/ours/rich-devid.pkg; do
    b=$(basename "$f")
    "$pkgutil" --bom "$f" | tail -1 | xargs cat > "$work/bom"
    rm -rf /tmp/"$b".boms.*
    cmp -s "$work/bom" "$dir/apple/$b.bom" || fail "$b --bom"
    "$pkgutil" --expand "$f" "$work/$b.expand" || fail "$b --expand failed"
    "$pkgutil" --expand-full "$f" "$work/$b.full" || fail "$b --expand-full failed"

    for kind in expand full; do
      python3 - "$dir/apple/trees/$b.$kind" "$work/$b.$kind" <<'PY' || fail "$b --$kind tree"
import os, stat, sys

def walk(root):
    out = {}
    for d, ds, fs in os.walk(root):
        for n in ds + fs:
            p = os.path.join(d, n)
            st = os.lstat(p)
            data = None
            if stat.S_ISREG(st.st_mode):
                data = open(p, 'rb').read()
            elif stat.S_ISLNK(st.st_mode):
                data = os.readlink(p)
            out[os.path.relpath(p, root)] = (st.st_mode & 0o7777,
                                             stat.S_IFMT(st.st_mode), data)
    return out

a, b = walk(sys.argv[1]), walk(sys.argv[2])
if a != b:
    for k in sorted(set(a) | set(b)):
        if a.get(k) != b.get(k):
            print('differs:', k)
    sys.exit(1)
PY
    done
  done

  echo "compared $n packages, $bad differ"
  [ "$bad" = 0 ]
  ;;
*)
  echo "usage: macos-check.sh input|prepare|check|compare <dir>" 1>&2
  exit 2
  ;;
esac
