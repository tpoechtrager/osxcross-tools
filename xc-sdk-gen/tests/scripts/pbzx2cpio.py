#!/usr/bin/env python3
# Writes the cpio archive of a pbzx stream (the Payload of a package) to the
# standard output, decoded with Python's lzma: the reference of xc-sdk-gen
# uses it in the place of the pbzx program. A gzip or bzip2 payload (the
# Command Line Tools before Xcode 8.3) is decoded as well.
#
# Usage: pbzx2cpio.py <Payload>

import bz2
import gzip
import lzma
import struct
import sys


def main():
    with open(sys.argv[1], "rb") as f:
        magic = f.read(4)
        out = sys.stdout.buffer
        if magic == b"pbzx":
            f.read(8)
            while True:
                head = f.read(16)
                if len(head) < 16:
                    break
                usize, ssize = struct.unpack(">QQ", head)
                data = f.read(ssize)
                out.write(data if usize == ssize else lzma.decompress(data))
        elif magic[:2] == b"\x1f\x8b":
            f.seek(0)
            with gzip.GzipFile(fileobj=f) as g:
                while True:
                    block = g.read(1 << 20)
                    if not block:
                        break
                    out.write(block)
        elif magic[:3] == b"BZh":
            f.seek(0)
            out.write(bz2.decompress(f.read()))
        else:
            sys.exit("pbzx2cpio.py: unknown format")


main()
