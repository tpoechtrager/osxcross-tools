#!/usr/bin/env bash
#
# corpus.sh <obj> <xc-unpack-root>: writes the start corpus of the tool
# target to <obj>/corpus/tool/. The files are the cases of the tests
# (tests/scripts/gen-fixtures.py) up to 1 MiB, each with a header (see
# fuzz-tool.cpp) for some of the commands: "ls -s" for every case, "x" and
# "x -f" for the cases of the checks of "x" (x-* and h-*), "info" and "cat"
# for the others, and "cat" and "x" of the first file that the case lists.
# Called by "make corpus".

set -eu

obj=$1
root=$2
python=${PYTHON:-python3}
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work" "$out/tool"
mkdir -p "$work" "$out/tool"

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

"$python" -I - "$work/data" "$out/tool" <<'PYTHON'
import os
import sys

data, out = sys.argv[1], sys.argv[2]

LS_S, INFO, CAT, CAT_PATH, X, X_PATH, X_TWICE = 1, 2, 3, 4, 5, 6, 7
NO_VERIFY, VERIFY_SIGNATURE = 8, 64
# The numbers of --format in fuzz-tool.cpp.
XAR, PKG = 1, 15


def seed(name, mode, raw, path=b"", fmt=0):
    with open(os.path.join(out, "%s-%d-%d" % (name, mode, fmt)), "wb") as f:
        f.write(bytes([mode, fmt, len(path)]) + path + raw)


def first_file(name):
    """The first file that the expectations of the case list, or None."""
    for ext in (".cat", ".x"):
        try:
            lines = open(os.path.join(data, name + ext), "rb").readlines()
        except OSError:
            continue
        for line in lines:
            fields = line.rstrip(b"\n").split(b"\t")
            if len(fields) > 1 and fields[1] in (b"file", b"sha1") and \
                    len(fields[0]) < 256:
                return fields[0]
    return None


for entry in sorted(os.listdir(data)):
    if not entry.endswith(".in"):
        continue
    name = entry[:-3]
    raw = open(os.path.join(data, entry), "rb").read()
    if len(raw) > 1 << 20:
        continue
    seed(name, LS_S, raw)
    if name.startswith(("x-", "h-")):
        seed(name, X, raw)
        seed(name, X_TWICE, raw)
    else:
        seed(name, INFO, raw)
        seed(name, CAT, raw)
    path = first_file(name)
    if path is not None:
        seed(name, CAT_PATH, raw, path)
        seed(name, X_PATH, raw, path)
    if name in ("xip", "pkg-flat", "pkg-product"):
        seed(name, LS_S, raw, fmt=XAR)
    if name == "xar-signed":
        seed(name, LS_S | VERIFY_SIGNATURE, raw)
    if name == "xar-compressed":
        seed(name, CAT_PATH | NO_VERIFY, raw, path or b"")
PYTHON

echo "  tool: $(ls "$out/tool" | wc -l) files"
