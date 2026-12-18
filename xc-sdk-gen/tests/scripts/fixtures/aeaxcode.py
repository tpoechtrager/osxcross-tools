# Test data for .aea input of the whole tool: AEA files with the made-up
# Xcodes of fixtures/xip.py in them (an Apple Archive of the tree, sorted by
# the bytes of the paths as in Xcode_27.3.aea, with every hard link holding
# its data). What the tarballs must contain is the expectation of the .xip
# case of the same tree.
#
#   <name>.in                  the .aea file
#   <name>.<tarball>.expect    the expected entries of a tarball (check-tar.py)
#   <name>.plan                the names of the tarballs of "-p all"
#   <name>.damaged-<n>.in      the same file with one byte of segment <n>
#                              changed, so that its SHA-256 is wrong

import os

from . import aar, aea, common, xip

CASES = ("sorted", "tree", "chunk-512", "one-chunk", "toolchain-lib",
         "toolchain-both", "toolchain-none", "beta-only", "beta-and-release",
         "names", "no-macos")


def stream(tree, order="path"):
    """The Apple Archive of a tree: sorted by path, or in the order of the
    cpio archive of the .xip ("tree": a parent before its children)."""
    if order == "path":
        paths = sorted(tree.entries, key=lambda p: p.encode("utf-8"))
    else:
        paths = xip.cpio_order(tree, "tree", 1)
    out = b""
    for p in paths:
        e = tree.entries[p]
        if e.kind == xip.DIR:
            out += aar.directory(p, 0o40000 | e.mode)
        elif e.kind == xip.LINK:
            out += aar.symlink(p, e.link, 0o120000 | e.mode)
        else:
            out += aar.regular(p, e.data, 0o100000 | e.mode)
    return out


def write(directory):
    m = common.Manifest(directory)
    cases = dict((c[0], c) for c in xip.cases())

    for case in CASES:
        _, tree, order, chunk, checksum, expect, seed = cases[case]
        payload = stream(tree)
        # The segments are as large as the chunks of the .xip.
        name = "aea-" + case
        data = aea.build(payload, chunk, 3)
        m.add(name, "aea", data, b"")
        xip.write_expectation(m, name, tree)

    # The same Xcode in the order of a tree: the records are not sorted, so
    # the search by path cannot be used.
    tree = cases["tree"][1]
    m.add("aea-unsorted", "aea", aea.build(stream(tree, "tree"), 4096, 256),
          b"")
    xip.write_expectation(m, "aea-unsorted", tree)

    # A segment with a byte changed in a raw copy of the data: only the
    # SHA-256 of the segment finds it. Segments of random data are stored
    # raw, so the file is written so that the data of the macOS SDK is.
    tree = cases["sorted"][1]
    payload = stream(tree)
    good = aea.build(payload, 4096, 256)
    info, segments = aea.parse(good)
    raw = [i for i, s in enumerate(segments) if s["raw"]]
    assert raw, "no raw segment"
    # The segment is one that the SDK of macOS needs: the first raw one
    # inside the data of big.bin of the macOS SDK.
    marker = b"MacOSX.sdk/System/Library/big.bin"
    at = payload.index(marker)
    wanted = None
    for i, s in enumerate(segments):
        if s["raw"] and s["start"] > at:
            wanted = i
            break
    assert wanted is not None
    damaged = bytearray(good)
    damaged[segments[wanted]["offset"] + 100] ^= 0x01
    m.add("aea-damaged", "aea", bytes(damaged), b"")
    xip.write_expectation(m, "aea-damaged", tree)
    with open(os.path.join(directory, "aea-damaged.segment"), "w") as f:
        f.write("%d\n" % wanted)
    m.close()
