#!/usr/bin/env bash
#
# corpus.sh <obj> <xc-sdk-gen-root>: writes the start corpus of the targets
# sdk and tool to <obj>/corpus/<target>/. The files come from the test
# fixtures (tests/scripts/gen-fixtures.py). Called by "make corpus".

set -eu

obj=$1
root=$2
python=${PYTHON:-python3}
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work"
mkdir -p "$work" "$out/sdk" "$out/tool"

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

"$python" -I - "$work/data" "$out" "$root/tests/scripts" <<'PYTHON'
import gzip
import os
import sys

data, out = sys.argv[1], sys.argv[2]
sys.path.insert(0, sys.argv[3])

seeds = [
    "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/"
    "MacOSX27.3.sdk/usr/include/stdio.h\nMacOSX27.3.sdk\nMacOSX.sdk\n"
    "MacOSX27.sdk\nMacOSX.sdk\n./Xcode-beta.app/Contents/Developer/"
    "Toolchains/XcodeDefault.xctoolchain/usr/include/c++/v1/vector\n"
    "usr/include/c++/v1\nmacos,ios,all\n",
    "iPhoneOS18.5.sdk\niPhoneOS.sdk\niPhoneOS18.sdk\niPhoneOS.sdk\n"
    "MacOS10.9.sdk\nMacOSX10.14.Patch.sdk\n",
]
for i, text in enumerate(seeds):
    with open(os.path.join(out, "sdk", "seed%d" % i), "w") as f:
        f.write(text)

# Whole files of every kind: an .xip, a .dmg, an .aea, the Command Line
# Tools, Xcode 1 and 2 with SDK packages in pax archives and the Lion
# installer. Only the small ones.
for directory in ("xip", "dmg", "aeaxcode", "clt", "oldxcode", "installer"):
    base = os.path.join(data, directory)
    for line in open(os.path.join(base, "manifest.txt")):
        name = line.split("\t")[0]
        raw = open(os.path.join(base, name + ".in"), "rb").read()
        if len(raw) <= 700000:
            with open(os.path.join(out, "tool", name), "wb") as f:
                f.write(raw)
            # Even sizes list the SDKs, odd ones also write the tarballs: a
            # byte that no format looks at (the end of an .aea, a .dmg
            # without the trailer's padding, ...) is added to get the other.
            if len(raw) % 2 == 0:
                with open(os.path.join(out, "tool", name + "-odd"),
                          "wb") as f:
                    f.write(raw + b"\0")

# The Lion installer of the tests has a payload of 3 MB; this one has the
# same layout with small packages. Its size is odd, so the target writes the
# tarballs (a byte added to a disk image would hide its trailer).
from fixtures import clt, common, installer, xip  # noqa: E402

entries = clt.directory_chain(installer.PACKAGES.rstrip("/"))
for number, name in enumerate(("MacOSX10.6.pkg", "MacOSX10.7.pkg",
                               "iPhoneSDK4_3.pkg", "Other.pkg")):
    entries.append((installer.PACKAGES + name, xip.FILE, 0o644,
                    common.random_bytes(name, 3000), "", 10 + number, 1))
with open(os.path.join(out, "tool", "lion-small"), "wb") as f:
    f.write(installer.installer_image(gzip.compress(clt.odc(entries), 6)))
PYTHON
