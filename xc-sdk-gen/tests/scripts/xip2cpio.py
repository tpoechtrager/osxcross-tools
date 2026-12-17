#!/usr/bin/env python3
# Writes the cpio archive that is inside an Xcode .xip to the standard output:
# the Content of the XAR archive is a pbzx stream, which is decoded here with
# Python's lzma. This is the first step of the reference for xc-sdk-gen, in
# the place of the xar and pbzx programs of gen_sdk_package_pbzx.sh.
#
# Usage: xip2cpio.py <file.xip>

import lzma
import re
import struct
import sys
import zlib


def main():
    path = sys.argv[1]
    f = open(path, "rb")
    magic, size, version, length, ulength, alg = struct.unpack(
        ">4sHHQQI", f.read(28))
    assert magic == b"xar!", "not a XAR archive"
    f.seek(size)
    toc = zlib.decompress(f.read(length)).decode("utf-8")
    heap = size + length
    content = None
    for m in re.finditer(r'<file id="\d+">(.*?)</file>', toc, re.S):
        body = m.group(1)
        if re.search(r"<name>Content</name>", body):
            offset = int(re.search(r"<offset>(\d+)</offset>", body).group(1))
            size_ = int(re.search(r"<length>(\d+)</length>", body).group(1))
            content = (heap + offset, size_)
    assert content, "no Content in the archive"
    start, total = content
    f.seek(start)
    assert f.read(4) == b"pbzx"
    f.read(8)
    pos = start + 12
    out = sys.stdout.buffer
    while pos < start + total:
        f.seek(pos)
        usize, ssize = struct.unpack(">QQ", f.read(16))
        data = f.read(ssize)
        out.write(data if usize == ssize else lzma.decompress(data))
        pos += 16 + ssize


main()
