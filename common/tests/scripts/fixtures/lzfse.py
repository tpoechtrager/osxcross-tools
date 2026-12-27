# Test data for compress/lzfse: LZFSE buffers that are written by hand from
# the block layout. Blocks that are compressed with LZFSE itself ("bvx1",
# "bvx2") need the encoder of the library, so they are made by the tests when
# the library is there. Here: stored blocks ("bvx-"), blocks with LZVN data
# ("bvxn", from the streams of lzvn.py) and the end block ("bvx$"), and
# damaged buffers. The expected output is the data that went in.

import struct

from . import common, lzvn

END = b"bvx$"


def stored(data):
    return b"bvx-" + struct.pack("<I", len(data)) + data


def encode(data):
    """An LZFSE buffer of 'data' that needs no LZFSE compressor: one block
    with LZVN data (or, for data that does not shrink, a stored block) and
    the end block."""
    packed = lzvn.compress(data)
    if len(packed) < len(data):
        return lzvn_block(packed, len(data)) + END
    return stored(data) + END


def lzvn_block(packed, size):
    return b"bvxn" + struct.pack("<II", size, len(packed)) + packed


def write(directory):
    m = common.Manifest(directory)
    text = common.text_bytes("lzfse", 20000)
    m.add("end-only", "lzfse", END, b"")
    m.add("stored", "lzfse", stored(text) + END, text)
    m.add("stored-empty-block", "lzfse", stored(b"") + END, b"")
    m.add("stored-blocks", "lzfse", stored(text[:100]) + stored(text[100:]) +
          END, text)
    packed, data = lzvn.random_stream(3, 5000)
    m.add("lzvn", "lzfse", lzvn_block(packed, len(data)) + END, data)
    packed2, data2 = lzvn.random_stream(4, 3000)
    m.add("mixed-blocks", "lzfse", stored(text[:50]) +
          lzvn_block(packed, len(data)) + lzvn_block(packed2, len(data2)) +
          stored(b"xyz") + END, text[:50] + data + data2 + b"xyz")
    m.add("junk-after-end", "lzfse", stored(text) + END + b"junk", text)

    end_opcode = b"\x06" + bytes(7)
    m.add("lzvn-empty-block", "lzfse", lzvn_block(end_opcode, 0) + END, b"")

    # Damaged.
    m.add("lzvn-empty-block-damaged", "lzfse", lzvn_block(b"\xff", 0) + END,
          None)
    good = stored(text) + END
    m.add("no-end", "lzfse", stored(text), None)
    m.add("cut-stored", "lzfse", good[:5000], None)
    m.add("cut-header", "lzfse", good[:6], None)
    m.add("empty", "lzfse", b"", None)
    m.add("bad-magic", "lzfse", b"bvxX" + good[4:], None)
    m.add("stored-size-too-large", "lzfse", b"bvx-" + struct.pack(
        "<I", len(text) + 100) + text + END, None)
    m.add("lzvn-without-end-opcode", "lzfse", lzvn_block(packed[:-8], len(
        data)) + END, None)
    m.add("lzvn-too-short", "lzfse", lzvn_block(packed, len(data) + 10) + END,
          None)
    m.close()
