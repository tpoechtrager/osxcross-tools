#!/usr/bin/env bash
# Run in a disposable tree. Build both tools without cleaning between
# configurations and decode a small Apple Archive with each binary.
set -eu
cd "$(dirname "$0")/../../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
(
  cd xc-sdk-gen/tests/scripts
  python3 -B - "$work/sample.aea" <<'PY'
import sys
from fixtures import aea, aeaxcode, xip

with open(sys.argv[1], "wb") as out:
    out.write(aea.build(aeaxcode.stream(xip.xcode()), 65536, 4,
                        compression="lzfse"))
PY
)

failed=0
for setting in 0 1 0; do
  for tool in xc-unpack xc-sdk-gen; do
    make -C "$tool" LZFSE=$setting
    if [ "$tool" = xc-unpack ]; then
      args=(ls)
      unsupported=4
    else
      args=(--list)
      unsupported=1
    fi
    status=0
    "$tool/$tool" "${args[@]}" "$work/sample.aea" >"$work/out" \
      2>"$work/err" || status=$?
    echo "$tool LZFSE=$setting exited with status $status"
    if [ "$setting" = 1 ]; then
      [ "$status" = 0 ] && grep -q MacOSX "$work/out" || failed=1
    else
      [ "$status" = "$unsupported" ] && grep -q LZFSE=1 "$work/err" || failed=1
    fi
  done
done
exit "$failed"
