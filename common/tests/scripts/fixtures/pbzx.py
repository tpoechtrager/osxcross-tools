# Test data for archive/pbzx: streams that a small writer here makes with
# Python's lzma, and damaged ones. The expected result is a listing:
#
#   <offset> TAB <stored size> TAB <size> TAB <start> TAB <raw 0/1>
#       TAB <result>
#
# 'result' is "ok" (the chunk decodes to <name>.data at <start>), "decodes"
# (it decodes, but a size field before it is wrong, so the data is not at
# <start>) or "fail" (decoding must fail).

import lzma
import os
import struct
import zlib

from . import common, lzfse


def chunk_bytes(data, size, raw=None, xz_check=lzma.CHECK_NONE):
    """The chunks of 'data': (size field, stored bytes, raw)."""
    chunks = []
    for start in range(0, len(data), size):
        part = data[start:start + size]
        packed = lzma.compress(part, format=lzma.FORMAT_XZ, check=xz_check)
        is_raw = len(packed) >= len(part) if raw is None else raw
        chunks.append((len(part), part if is_raw else packed, is_raw))
    return chunks


def stream(chunks, flags=0x01000000, magic=b"pbzx"):
    out = magic + struct.pack(">Q", flags)
    for size, stored, _ in chunks:
        out += struct.pack(">QQ", size, len(stored)) + stored
    return out


def expected(m, case, chunks, payload, results=None):
    lines = []
    offset = 12
    start = 0
    for i, (size, stored, raw) in enumerate(chunks):
        offset += 16
        result = results[i] if results else "ok"
        lines.append("%d\t%d\t%d\t%d\t%d\t%s" % (offset, len(stored), size,
                                                  start, 1 if raw else 0,
                                                  result))
        offset += len(stored)
        start += size
    with open(os.path.join(m.directory, case + ".data"), "wb") as f:
        f.write(payload)
    return ("\n".join(lines) + "\n").encode("utf-8")


def good(m, case, payload, size, **kw):
    chunks = chunk_bytes(payload, size, **kw)
    m.add(case, "pbzx", stream(chunks), expected(m, case, chunks, payload))


def write(directory):
    m = common.Manifest(directory)
    text = common.text_bytes("pbzx", 300000)
    noise = common.random_bytes("pbzx", 200000)
    good(m, "text", text, 65536)
    good(m, "random-raw", noise, 65536)
    good(m, "mixed", text[:70000] + noise[:70000] + text[:70000] +
         noise[:100000], 65536)
    good(m, "one-chunk", text[:1000], 1 << 20)
    good(m, "exact-multiple", text[:65536 * 3], 65536)
    good(m, "one-byte-tail", text[:65536 * 2 + 1], 65536)
    good(m, "tiny-chunks", text[:5000], 7)
    good(m, "all-xz-even-if-bigger", noise[:30000], 10000, raw=False)
    good(m, "all-raw-even-if-small", text[:30000], 10000, raw=True)
    good(m, "sixteen-mib-chunks", text[:200000] * 5, 16 << 20)
    good(m, "xz-with-crc64", text[:100000], 40000, xz_check=lzma.CHECK_CRC64)
    m.add("no-chunks", "pbzx", stream([]), b"")
    m.add("other-flags", "pbzx", stream(chunk_bytes(text[:1000], 1000),
                                        flags=0), expected(
        m, "other-flags", chunk_bytes(text[:1000], 1000), text[:1000]))

    chunks = chunk_bytes(text[:100000], 40000)
    ok = stream(chunks)
    # Listing works, decoding does not.
    lying = [(chunks[0][0] + 5, chunks[0][1], chunks[0][2])] + chunks[1:]
    m.add("size-too-large", "pbzx", stream(lying),
          expected(m, "size-too-large", lying, text[:100000],
                   ["fail"] + ["decodes"] * (len(chunks) - 1)))
    lying = [(chunks[0][0] - 5, chunks[0][1], chunks[0][2])] + chunks[1:]
    m.add("size-too-small", "pbzx", stream(lying),
          expected(m, "size-too-small", lying, text[:100000],
                   ["fail"] + ["decodes"] * (len(chunks) - 1)))
    broken = bytearray(chunks[0][1])
    broken[len(broken) // 2] ^= 0xff
    lying = [(chunks[0][0], bytes(broken), False)] + chunks[1:]
    m.add("corrupt-xz", "pbzx", stream(lying),
          expected(m, "corrupt-xz", lying, text[:100000],
                   ["fail"] + ["ok"] * (len(chunks) - 1)))

    # The streams of "aa archive -a <algorithm>" have the same layout with
    # another letter and 4 MiB chunks (here smaller): zlib, LZFSE (stored
    # and LZVN blocks), LZ4 and LZBITMAP, which are listed but not decoded.
    kinds = common.Manifest(os.path.join(os.path.dirname(directory), "pbzkinds"))
    part = text[:60000]
    for letter, encode in ((b"z", zlib.compress), (b"e", lzfse.encode)):
        chunks = []
        for start in range(0, len(part), 25000):
            piece = part[start:start + 25000]
            packed = encode(piece)
            chunks.append((len(piece), packed, False))
        kinds.add("pbz" + letter.decode(), "pbzx",
                  stream(chunks, 4 << 20, b"pbz" + letter), part)
        # A chunk that does not shrink is stored.
        kinds.add("pbz" + letter.decode() + "-raw", "pbzx", stream(
            [(len(noise[:5000]), noise[:5000], True)], 4 << 20,
            b"pbz" + letter), noise[:5000])
    for letter in (b"4", b"b"):
        chunks = [(len(part), b"bv41" + bytes(100), False)]
        kinds.add("pbz" + letter.decode(), "pbzx", stream(
            chunks, 4 << 20, b"pbz" + letter), None)
        kinds.add("pbz" + letter.decode() + "-raw", "pbzx", stream(
            [(len(noise[:5000]), noise[:5000], True)], 4 << 20,
            b"pbz" + letter), noise[:5000])
    bad = lfs = lzfse.encode(part[:30000])
    kinds.add("pbze-cut", "pbzx", stream(
        [(30000, lfs[:-4] + bytes(4), False)], 4 << 20, b"pbze"), None)
    kinds.add("pbzz-corrupt", "pbzx", stream(
        [(len(part), zlib.compress(part)[:-3] + b"xyz", False)], 4 << 20,
        b"pbzz"), None)
    kinds.close()

    bad = {
        "empty": b"",
        "short": b"pbzx\0\0\0",
        "bad-magic": b"pbzy" + ok[4:],
        "chunk-header-cut": ok[:12 + 10],
        "chunk-data-cut": ok[:-1],
        "tail-of-15-bytes": ok + bytes(15),
        "tail-of-16-bytes-of-zeros": ok + bytes(16),
        "size-zero": b"pbzx" + bytes(8) + struct.pack(">QQ", 0, 3) + b"abc",
        "stored-zero": b"pbzx" + bytes(8) + struct.pack(">QQ", 3, 0),
        "size-too-big": b"pbzx" + bytes(8) +
        struct.pack(">QQ", (1 << 30) + 1, 3) + b"abc",
        "stored-too-big": b"pbzx" + bytes(8) + struct.pack(">QQ", 3, 4) +
        b"abc",
        "stored-huge": b"pbzx" + bytes(8) +
        struct.pack(">QQ", 3, 0xffffffffffffffff) + b"abc",
    }
    for name, data in bad.items():
        m.add("invalid-" + name, "pbzx", data, None)
    m.close()
