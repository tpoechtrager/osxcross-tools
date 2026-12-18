#!/usr/bin/env bash
#
# corpus-aea.sh <obj> <xc-sdk-gen-root>: writes the start corpus of the
# targets aea and aar to <obj>/corpus/<target>/. The files come from the test
# fixtures (tests/scripts/gen-fixtures.py). Called by "make corpus".

set -eu

obj=$1
root=$2
python=${PYTHON:-python3}
work=$obj/corpus-aea-src
out=$obj/corpus

rm -rf "$work"
mkdir -p "$work" "$out/aea" "$out/aar"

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
