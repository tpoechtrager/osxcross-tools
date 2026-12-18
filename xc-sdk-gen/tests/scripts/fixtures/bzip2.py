# Test data for compress/bzip2: streams from Python's bz2 (libbz2) and from
# the bzip2 tool, runs that stress the run length coding, several blocks and
# streams, and damaged copies. The expected result comes from Python's bz2,
# which also refuses data after the last stream.

import bz2
import random
import shutil
import subprocess

from . import common


def reference(data):
    """The decoded data, or None if libbz2 refuses the input (it ignores
    bytes after the last stream, but empty input is a truncated stream)."""
    if not data:
        return None
    try:
        return bz2.decompress(data)
    except (OSError, ValueError):
        return None


def crosscheck(data):
    """The reference against 'bzip2 -dc', if the tool exists."""
    expected = reference(data)
    tool = shutil.which("bzip2")
    if tool and data:
        p = subprocess.run([tool, "-dc"], input=data, stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL)
        got = p.stdout if p.returncode == 0 else None
        assert got == expected, "reference and bzip2 disagree"
    return expected


def samples():
    rnd = random.Random("bzip2runs")
    runs = bytearray()
    for n in list(range(1, 12)) + [250, 251, 254, 255, 256, 257, 258, 259,
                                   300, 1000, 5000]:
        runs += bytes([rnd.randrange(256)]) * n + bytes([rnd.randrange(256)])
    return [("empty", b""), ("one", b"x"), ("two-same", b"aa"),
            ("four-same", b"aaaa"), ("five-same", b"aaaaa"),
            ("text", common.text_bytes("bz", 300000)),
            ("random", common.random_bytes("bzr", 70000)),
            ("zeros", bytes(2000000)),
            ("runs", bytes(runs)),
            ("all-bytes", bytes(range(256)) * 40),
            ("alternating", b"ab" * 50000)]


def write(directory):
    m = common.Manifest(directory)

    for name, data in samples():
        for level in (1, 5, 9):
            if len(data) > 100000 and level == 5:
                continue
            packed = bz2.compress(data, level)
            m.add("%s-l%d" % (name, level), "bzip2", packed,
                  crosscheck(packed))

    # Several blocks: 100 kB blocks at level 1.
    big = common.text_bytes("bzblocks", 900000)
    packed = bz2.compress(big, 1)
    m.add("blocks-l1", "bzip2", packed, crosscheck(packed))
    mixed = common.random_bytes("bzmix", 150000) + bytes(300000) + big[:50000]
    packed = bz2.compress(mixed, 1)
    m.add("blocks-mixed-l1", "bzip2", packed, crosscheck(packed))

    tool = shutil.which("bzip2")
    if tool:
        p = subprocess.run([tool, "-c", "-3"], input=big, stdout=subprocess.PIPE)
        m.add("tool-l3", "bzip2", p.stdout, crosscheck(p.stdout))

    a = bz2.compress(b"first stream\n")
    b = bz2.compress(common.text_bytes("second", 5000), 2)
    for name, data in (("two-streams", a + b),
                       ("garbage-at-end", a + b"garbage"),
                       ("zeros-at-end", a + bytes(4)),
                       ("garbage-between", a + b"xyz" + b),
                       ("no-data", b""),
                       ("bad-magic", b"BZx" + a[3:]),
                       ("bad-level-0", a[:3] + b"0" + a[4:]),
                       ("bad-level-a", a[:3] + b"a" + a[4:]),
                       ("magic-only", b"BZh9"),
                       ("truncated-header", a[:6]),
                       ("truncated-trailer", a[:-3]),
                       ("truncated-block", a[:20]),
                       ("empty-stream-then-data", bz2.compress(b"") + b)):
        m.add(name, "bzip2", data, crosscheck(data))

    rnd = random.Random("bzdamage")
    sources = [bz2.compress(common.text_bytes(i, 3000 + 500 * i), 1 + i % 9)
               for i in range(5)]
    for n in range(300):
        bad = bytearray(sources[n % len(sources)])
        kind = rnd.choice(("flip", "flip", "cut", "byte"))
        pos = rnd.randrange(len(bad))
        if kind == "flip":
            bad[pos] ^= 1 << rnd.randrange(8)
        elif kind == "byte":
            bad[pos] = rnd.randrange(256)
        else:
            del bad[pos:]
        m.add("damaged-%d" % n, "bzip2", bytes(bad), reference(bytes(bad)))
    m.close()
