#!/bin/sh
#
# Compares the certificates in this directory with the files that Apple
# publishes. It reports changed files, files that cannot be downloaded,
# certificates that expire within 90 days, and certificates on Apple's page
# that are neither in a list nor in 'ignored' below.
#
# Usage: update-certs.sh [--write]
#   --write   replace the changed files; review them before you commit them
#
# It needs openssl and curl, wget, fetch or ftp. The exit status is 1 if a
# file differs and was not replaced, if a download failed, or if Apple's page
# has a certificate that is in no list and not ignored, or no certificate name
# at all. --write does not add certificates. A certificate that expires soon
# does not change the exit status.

set -eu

dir=$(cd "$(dirname "$0")" && pwd)
here=$(cd "$dir/.." && pwd)
name=update-certs
page=https://www.apple.com/certificateauthority/
tab=$(printf '\t')
write=0

# On Apple's page, but not needed by the tools.
ignored="
AppleAAI2CA.cer AppleAAICA.cer AppleAAICAG3.cer
AppleApplicationIntegrationCA5G1.cer AppleApplicationIntegrationCA7G1.cer
AppleISTCA2G1.cer AppleISTCA8G1.cer ApplePlatformEncryptionECCCA1G1.cer
ApplePlatformSigningECCCA1G1.cer AppleRootCA-G2.cer
AppleSoftwareUpdateCertificationAuthority.cer AppleTimestampCA.cer
AppleTimestampCA2.cer AppleWWDRMPCA1G1.cer DevAuthCA.cer
"

. "$here/fetch-common.sh"

case ${1:-} in
  '') ;;
  --write) write=1; shift ;;
  *) echo "usage: update-certs.sh [--write]" 1>&2; exit 2 ;;
esac
[ $# -eq 0 ] || { echo "usage: update-certs.sh [--write]" 1>&2; exit 2; }

command -v openssl >/dev/null 2>&1 || fail "openssl not found"

work=$(mktemp -d "${TMPDIR:-/tmp}/update-certs.XXXXXX")
trap 'rm -rf "$work"' EXIT
status=0
known=" "

# describe <label> <file>
describe() {
  echo "  $1:"
  openssl x509 -inform DER -in "$2" -noout -subject -dates | sed 's/^/    /'
  echo "    SHA-256 $(file_sha256 "$2")"
}

# compare <file name> <url>
compare() {
  new=$work/$1

  if ! get "$2" "$new"; then
    echo "$1: cannot download $2"
    status=1
    return 0
  fi

  if ! openssl x509 -inform DER -in "$new" -noout 2>/dev/null; then
    echo "$1: $2 is not a certificate"
    status=1
    return 0
  fi

  if [ -f "$dir/$1" ] && cmp -s "$dir/$1" "$new"; then
    echo "$1: unchanged"
  else
    echo "$1: differs from $2"
    [ ! -f "$dir/$1" ] || describe "here" "$dir/$1"
    describe "Apple" "$new"

    if [ "$write" = 1 ]; then
      cat "$new" > "$dir/$1"
      echo "  written"
    else
      status=1
    fi
  fi
}

# check_expiry <file name>
check_expiry() {
  [ -f "$dir/$1" ] || return 0

  if ! openssl x509 -inform DER -in "$dir/$1" -noout \
       -checkend 7776000 >/dev/null; then
    end=$(openssl x509 -inform DER -in "$dir/$1" -noout -enddate)
    echo "  expires soon or has expired: ${end#notAfter=}"
  fi
}

for list in roots.txt intermediates.txt; do
  while IFS="$tab" read -r file url || [ -n "$file" ]; do
    case $file in
      ''|'#'*) continue ;;
    esac

    known="$known$file "
    compare "$file" "$url"
    check_expiry "$file"
  done < "$dir/$list"
done

if get "$page" "$work/page"; then
  # Unquoted, to make one line of the names.
  # shellcheck disable=SC2086
  known="$known$(echo $ignored) "

  files=$(grep -o '[A-Za-z0-9._-]*\.cer"' "$work/page" | tr -d '"' | sort -u)

  if [ -z "$files" ]; then
    echo "no .cer names on $page; adjust the search in update-certs.sh"
    status=1
  fi

  for file in $files; do
    case $known in
      *" $file "*) ;;
      *)
        echo "$file: new on $page; add it to roots.txt or intermediates.txt," \
             "or to 'ignored' in update-certs.sh"
        status=1
        ;;
    esac
  done
else
  echo "cannot download $page"
  status=1
fi

exit $status
