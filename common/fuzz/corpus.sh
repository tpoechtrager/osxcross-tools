#!/usr/bin/env bash
#
# corpus.sh <obj> <common> <target>...: writes the start corpus of the fuzz
# targets to <obj>/corpus/<target>/. The files come from the test fixtures
# (tests/scripts/gen-fixtures.py). Called by "make corpus".

set -eu

obj=$1
root=$2
shift 2
targets=("$@")
python=${PYTHON:-python3}
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work" "$out"
mkdir -p "$work" "$out"

for target in "${targets[@]}"; do
  mkdir -p "$out/$target"
done

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

"$python" -I - "$work/data" "$out" "${targets[@]}" <<'PYTHON'
import os
import sys

data, out = sys.argv[1], sys.argv[2]
targets = sys.argv[3:]


def cases(directory, limit):
    """(name, format, input) of the cases, the small ones first."""
    base = os.path.join(data, directory)
    result = []
    for line in open(os.path.join(base, "manifest.txt")):
        name, fmt, _ = line.rstrip("\n").split("\t")
        raw = open(os.path.join(base, name + ".in"), "rb").read()
        if len(raw) <= limit:
            result.append((name, fmt, raw))
    return result


for target in ("xz", "adc"):
    if target in targets:
        for name, fmt, raw in cases(target, 20000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

for target in ("xar", "pbzx", "udif"):
    if target in targets:
        for name, fmt, raw in cases(target, 400000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

if "hfsplus" in targets:
    # The small volumes (the HFSX one and the one without permissions).
    for name, fmt, raw in cases("hfsplus", 300000):
        with open(os.path.join(out, "hfsplus", name), "wb") as f:
            f.write(raw)

if "cpio" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in cases("cpio", 20000):
        for first in (1, 0x81, 0x10):
            with open(os.path.join(out, "cpio", "%s-%d" % (name, first)),
                      "wb") as f:
                f.write(bytes([first]) + raw)

for target in ("aea", "xml"):
    if target in targets:
        for name, fmt, raw in cases(target,
                                    400000 if target == "aea" else 100000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

if "aar" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in cases("aar", 20000):
        for first in (1, 0x81, 0x10):
            with open(os.path.join(out, "aar", "%s-%d" % (name, first)),
                      "wb") as f:
                f.write(bytes([first]) + raw)

if "partitions" in targets:
    # The tables are in the first sectors of a disk of 4 MiB.
    for name, fmt, raw in cases("partitions", 1 << 30):
        with open(os.path.join(out, "partitions", name), "wb") as f:
            f.write(raw[:70000])
PYTHON
