#!/usr/bin/env bash
#
# pkg-seeds.sh <out> <work>: writes installer packages as seeds to <out>: the
# unsigned ones of pkg-seeds.py as unsigned-*.pkg and, signed with
# productsign and the identities of the test PKI (mkpki.sh, needs the openssl
# tool), as signed-*.pkg (Developer ID Installer) and mas-*.pkg (3rd Party
# Mac Developer Installer). productsign is built if it is not (no time-stamp,
# so no network is needed). Without openssl, or if productsign cannot be
# built, only the unsigned ones are written. <work> is a scratch directory.
# Called by corpus.sh here and in pkgutil/fuzz.

set -eu

out=$1
work=$2
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
python=${PYTHON:-python3}
productsign=$here/../../productsign/productsign

mkdir -p "$out" "$work/unsigned"
"$python" -I "$here/pkg-seeds.py" "$work/unsigned"

for pkg in "$work"/unsigned/*.pkg; do
  cp "$pkg" "$out/unsigned-$(basename "$pkg")"
done

if [ ! -x "$productsign" ]; then
  make -C "$(dirname "$productsign")" -j4 > /dev/null 2>&1 || true
fi

if [ ! -x "$productsign" ] ||
   ! "$here/../tests/scripts/mkpki.sh" "$work/pki" > /dev/null 2>&1; then
  exit 0
fi

mkdir -p "$work/keychain"
for kind in developer-id-installer mac-installer; do
  cp "$work/pki/$kind-identity.pem" "$work/keychain/$kind.pem"
done

# Only the packages of the shapes that are worth signing: the damaged ones
# are signed too, so that the signature is valid and the members are not.
for pkg in "$work"/unsigned/*.pkg; do
  base=$(basename "$pkg")
  "$productsign" --keychain "$work/keychain" --sign "Developer ID Installer" \
    --timestamp=none "$pkg" "$out/signed-$base" > /dev/null 2>&1 || true
  "$productsign" --keychain "$work/keychain" --sign "Mac Developer Installer" \
    --timestamp=none "$pkg" "$out/mas-$base" > /dev/null 2>&1 || true
done
