#!/bin/sh
#
# Downloads every <LIBRARY>_URL and <LIBRARY>_URL2 of */*.version and checks
# its SHA-256. fetch.sh tries _URL2 only if _URL fails, so it does not notice
# a dead fallback, or a dead first URL that has one.
#
# Usage: check-urls.sh
#
# It needs the network. The exit status is 1 if a URL fails.

set -u

here=$(cd "$(dirname "$0")" && pwd)
name=check-urls
work=$(mktemp -d "${TMPDIR:-/tmp}/check-urls.XXXXXX") || exit 1
tarball=$work/tarball
failed=0

trap 'rm -f "$tarball"; rmdir "$work"' EXIT
trap 'exit 1' HUP INT TERM

. "$here/fetch-common.sh"

for file in "$here"/*/*.version; do
  lib=$(basename "$file" .version)
  upper=$(printf '%s' "$lib" | tr 'a-z' 'A-Z')
  . "$file"
  eval "sha256=\$${upper}_SHA256 url=\$${upper}_URL url2=\${${upper}_URL2:-}"

  # Unquoted: no argument if there is no fallback.
  for u in "$url" $url2; do
    rm -f "$tarball"

    if ! get "$u" "$tarball"; then
      echo "FAIL: $lib: cannot download $u"
      failed=1
    elif have=$(file_sha256 "$tarball"); [ "$have" != "$sha256" ]; then
      echo "FAIL: $lib: SHA-256 of $u is $have, expected $sha256"
      failed=1
    else
      echo "ok: $lib: $u"
    fi
  done
done

exit $failed
