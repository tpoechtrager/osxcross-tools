#!/usr/bin/env bash
#
# corpus-aea.sh <obj> <xc-sdk-gen-root>: writes the start corpus of the
# targets aea, aar, xml, partitions, sdk and tool to <obj>/corpus/<target>/. The files come from the test
# fixtures (tests/scripts/gen-fixtures.py). Called by "make corpus".

set -eu

obj=$1
root=$2
python=${PYTHON:-python3}
work=$obj/corpus-aea-src
out=$obj/corpus

rm -rf "$work"
mkdir -p "$work" "$out/aea" "$out/aar" "$out/xml" "$out/partitions" \
  "$out/sdk" "$out/tool"

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

"$python" -I - "$work/data" "$out" <<'PYTHON'
import os
import sys

data, out = sys.argv[1], sys.argv[2]


def cases(directory, limit):
    base = os.path.join(data, directory)
    for line in open(os.path.join(base, "manifest.txt")):
        name, fmt, _ = line.rstrip("\n").split("\t")
        raw = open(os.path.join(base, name + ".in"), "rb").read()
        if len(raw) <= limit:
            yield name, raw


for name, raw in cases("aea", 400000):
    with open(os.path.join(out, "aea", name), "wb") as f:
        f.write(raw)

# The first byte is the size of the pieces (odd: start at 0).
for name, raw in cases("aar", 20000):
    for first in (1, 0x81, 0x10):
        with open(os.path.join(out, "aar", "%s-%d" % (name, first)),
                  "wb") as f:
            f.write(bytes([first]) + raw)
PYTHON

"$python" -I - "$work/data" "$out" <<'PYTHON'
import os
import sys

data, out = sys.argv[1], sys.argv[2]


def cases(directory, limit):
    base = os.path.join(data, directory)
    for line in open(os.path.join(base, "manifest.txt")):
        name, fmt, _ = line.rstrip("\n").split("\t")
        raw = open(os.path.join(base, name + ".in"), "rb").read()
        if len(raw) <= limit:
            yield name, raw


for name, raw in cases("xml", 100000):
    with open(os.path.join(out, "xml", name), "wb") as f:
        f.write(raw)

# The tables are in the first sectors of a disk of 4 MiB.
for name, raw in cases("partitions", 1 << 30):
    with open(os.path.join(out, "partitions", name), "wb") as f:
        f.write(raw[:70000])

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

# Whole files of every kind: a .xip, a .dmg, an .aea and the Command Line
# Tools. Only the small ones.
for directory in ("xip", "dmg", "aeaxcode", "clt"):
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
PYTHON
