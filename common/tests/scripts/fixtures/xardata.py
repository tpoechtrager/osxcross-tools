# Test data for XarReader::readData(): archives with one member that is
# written by hand in every encoding, with a declared size that is right, too
# small or too large, and with damaged or cut-off data. The expectation of a
# good case is the content of the member; "error" cases have none.

import bz2
import lzma
import zlib

from . import common
from .xarodd import archive, data, file_element, toc


def member(packed, style, size, length=None):
    """An archive with the member 'file' whose heap data is 'packed'."""
    length = len(packed) if length is None else length
    return archive(toc(file_element("file", data(
        length=length, offset=20, size=size, encoding=style))), packed)


def write(directory):
    m = common.Manifest(directory)
    content = common.text_bytes("xardata", 200000)
    encoders = (
        ("stored", "application/octet-stream", lambda d: d),
        ("zlib", "application/x-gzip", zlib.compress),
        ("bzip2", "application/x-bzip2", bz2.compress),
        ("xz", "application/x-xz", lzma.compress),
        ("lzma", "application/x-lzma",
         lambda d: lzma.compress(d, format=lzma.FORMAT_ALONE)),
        # xar writes the xz container for application/x-lzma too.
        ("lzma-xz", "application/x-lzma", lzma.compress),
    )

    for name, style, encode in encoders:
        packed = encode(content)
        m.add("good-" + name, "xar", member(packed, style, len(content)),
              content)
        m.add("empty-" + name, "xar", member(encode(b""), style, 0), b"")
        # The table declares less or more than the data has.
        m.add("small-" + name, "xar", member(packed, style, len(content) - 1),
              None)
        m.add("large-" + name, "xar", member(packed, style, len(content) + 1),
              None)
        # The range is shorter than the stream.
        if name != "stored":
            m.add("cut-" + name, "xar",
                  member(packed, style, len(content), len(packed) // 2), None)
            damaged = bytearray(packed)
            damaged[len(damaged) // 2] ^= 0x5a
            m.add("damaged-" + name, "xar",
                  member(bytes(damaged), style, len(content)), None)

    # 4 MiB of zeros in a few hundred bytes with a declared size of 10: the
    # decoder must stop at the size and not produce the 4 MiB.
    bomb = zlib.compress(bytes(4 << 20))
    m.add("bomb-zlib", "xar", member(bomb, "application/x-gzip", 10), None)
    m.add("unknown-encoding", "xar",
          member(b"abcd", "application/x-unknown", 4), None)
    m.close()
