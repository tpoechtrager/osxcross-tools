# Test data for compress/xz: streams from Python's lzma and from the xz tool
# (several blocks, concatenated streams, padding) and damaged copies. The
# expected result is decided by a reference that follows the rules of the xz
# tool, and is compared with the tool itself if it is installed.

import lzma
import random
import shutil
import subprocess

from . import common

MAGIC = b"\xfd7zXZ\x00"

CHECKS = (("none", lzma.CHECK_NONE), ("crc32", lzma.CHECK_CRC32),
          ("crc64", lzma.CHECK_CRC64), ("sha256", lzma.CHECK_SHA256))


def reference(data):
    """The decoded data, or None if the xz tool would refuse it: streams may
    follow each other with padding of zero bytes (a multiple of 4) between
    them, anything else after a stream is an error."""
    out = bytearray()
    rest = data
    if not rest:
        return None
    while True:
        d = lzma.LZMADecompressor(format=lzma.FORMAT_XZ)
        try:
            out += d.decompress(rest)
        except lzma.LZMAError:
            return None
        if not d.eof:
            return None
        rest = d.unused_data
        stripped = rest.lstrip(b"\x00")
        pad = len(rest) - len(stripped)
        if not stripped:
            return bytes(out) if pad % 4 == 0 else None
        if pad % 4 != 0 or not stripped.startswith(MAGIC):
            return None
        rest = stripped


def xz_tool(args, data):
    tool = shutil.which("xz")
    if not tool:
        return None
    p = subprocess.run([tool] + args, input=data, stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL)
    return p


def crosscheck(data):
    """The reference against 'xz -dc', if the tool exists."""
    expected = reference(data)
    p = xz_tool(["-dc"], data)
    if p is not None:
        got = p.stdout if p.returncode == 0 else None
        assert got == expected, "reference and xz disagree"
    return expected


def samples():
    return [("empty", b""), ("one", b"x"),
            ("text", common.text_bytes("xz", 200000)),
            ("random", common.random_bytes("xzr", 70000)),
            ("zeros", bytes(1 << 20))]


def write(directory):
    m = common.Manifest(directory)

    for name, data in samples():
        for cname, check in CHECKS:
            for preset in (0, 5, 9 | lzma.PRESET_EXTREME):
                if len(data) > 100000 and (check != lzma.CHECK_CRC64 and
                                           preset == 5):
                    continue
                packed = lzma.compress(data, format=lzma.FORMAT_XZ,
                                       check=check, preset=preset)
                m.add("%s-%s-p%d" % (name, cname, preset & 15), "xz", packed,
                      crosscheck(packed))

    text = common.text_bytes("blocks", 500000)
    for threads in (1, 4):
        p = xz_tool(["-c", "-5", "-T%d" % threads, "--block-size=65536"],
                    text)
        if p is not None and p.returncode == 0:
            m.add("tool-blocks-t%d" % threads, "xz", p.stdout,
                  crosscheck(p.stdout))
    p = xz_tool(["-c", "-6e", "--check=sha256"], text)
    if p is not None and p.returncode == 0:
        m.add("tool-sha256", "xz", p.stdout, crosscheck(p.stdout))

    a = lzma.compress(b"first stream\n", format=lzma.FORMAT_XZ)
    b = lzma.compress(common.text_bytes("second", 5000), format=lzma.FORMAT_XZ,
                      check=lzma.CHECK_CRC32)
    for name, data in (("two-streams", a + b),
                       ("padded-between", a + bytes(4) + b),
                       ("padded-between-8", a + bytes(8) + b),
                       ("padded-at-end", a + bytes(4)),
                       ("padding-not-multiple-of-4", a + bytes(3)),
                       ("padding-between-not-4", a + bytes(5) + b),
                       ("garbage-at-end", a + b"garbage"),
                       ("garbage-after-padding", a + bytes(4) + b"garb"),
                       ("only-padding", bytes(4)),
                       ("no-data", b""),
                       ("bad-magic", b"\xfd7zXY\x00" + a[6:]),
                       ("magic-only", MAGIC),
                       ("truncated-header", a[:8]),
                       ("truncated-footer", a[:-3]),
                       ("truncated-index", a[:-14]),
                       ("empty-between-streams", a + a[:0] + b)):
        m.add(name, "xz", data, crosscheck(data))

    rnd = random.Random("xzdamage")
    sources = [lzma.compress(common.text_bytes(i, 3000 + 500 * i),
                             format=lzma.FORMAT_XZ, check=check)
               for i, (_, check) in enumerate(CHECKS)]
    for n in range(240):
        bad = bytearray(sources[n % len(sources)])
        kind = rnd.choice(("flip", "flip", "cut", "byte"))
        pos = rnd.randrange(len(bad))
        if kind == "flip":
            bad[pos] ^= 1 << rnd.randrange(8)
        elif kind == "byte":
            bad[pos] = rnd.randrange(256)
        else:
            del bad[pos:]
        m.add("damaged-%d" % n, "xz", bytes(bad), crosscheck(bytes(bad)))
    m.close()
