#!/usr/bin/env python3
# Writes the cpio archive that is inside an Xcode .xip to the standard output:
# the Content of the XAR archive is a pbzx stream, which is decoded here with
# Python's lzma. This is the first step of the reference for xc-sdk-gen, in
# the place of the xar and pbzx programs of gen_sdk_package_pbzx.sh.
#
# With --sdks, only the entries that gen_sdk_package.sh uses are written (the
# SDKs and the c++ and man directories of the toolchain), and the entries
# that have the data of their hard links: in the cpio archive of an .xip, only
# the first link of a file has the data, the others have the bytes
# "NULLcanary" and zeros, and cpio -i makes them links of the first. A later
# link that is written without its first link would be extracted with the
# placeholder. The archive is read twice for this (the first time to find
# the first links that are needed).
#
# Usage: xip2cpio.py [--sdks] <file.xip>

import lzma
import re
import struct
import sys
import zlib

WANTED = re.compile(
    r"^\./[^/]+\.app/Contents/Developer/(Platforms/[^/]+\.platform/Developer/"
    r"SDKs/|Toolchains/XcodeDefault\.xctoolchain/usr/(include/c\+\+|lib/c\+\+|"
    r"share/man)/)")


def open_content(path):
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
    return f, content


def chunks(f, content):
    start, total = content
    f.seek(start)
    assert f.read(4) == b"pbzx"
    f.read(8)
    pos = start + 12
    while pos < start + total:
        f.seek(pos)
        usize, ssize = struct.unpack(">QQ", f.read(16))
        data = f.read(ssize)
        yield data if usize == ssize else lzma.decompress(data)
        pos += 16 + ssize


class Reader:
    """Reads the odc archive from the chunks. The unread bytes of a chunk are
    in 'buf' from 'pos' on."""

    def __init__(self, it):
        self.it = it
        self.buf = b""
        self.pos = 0

    def read(self, n):
        parts = []
        while n > 0:
            if self.pos >= len(self.buf):
                try:
                    self.buf = next(self.it)
                except StopIteration:
                    break
                self.pos = 0
            k = min(n, len(self.buf) - self.pos)
            parts.append(self.buf[self.pos:self.pos + k])
            self.pos += k
            n -= k
        return b"".join(parts)

    def skip(self, n):
        while n > 0:
            if self.pos >= len(self.buf):
                try:
                    self.buf = next(self.it)
                except StopIteration:
                    return
                self.pos = 0
            k = min(n, len(self.buf) - self.pos)
            self.pos += k
            n -= k


def entries(reader, copy):
    """(index, header, name, size, data or None) of each entry; data only if
    copy(index, name) is true."""
    index = 0
    while True:
        header = reader.read(76)
        if len(header) < 76:
            return
        namesize = int(header[59:65], 8)
        size = int(header[65:76], 8)
        name = reader.read(namesize)[:-1].decode("utf-8", "surrogateescape")
        info = (int(header[6:12], 8), int(header[12:18], 8),
                int(header[18:24], 8), int(header[36:42], 8))
        if name == "TRAILER!!!":
            yield index, header, name, size, b"", info
            return
        data = None
        if copy(index, name, info):
            data = reader.read(size)
        else:
            reader.skip(size)
        yield index, header, name, size, data, info
        index += 1


def main():
    args = sys.argv[1:]
    only = "--sdks" in args
    path = [a for a in args if not a.startswith("--")][0]
    out = sys.stdout.buffer
    needed = set()
    if only:
        # The first pass: the first link of every group that has a wanted
        # later link.
        first = {}
        f, content = open_content(path)
        for index, header, name, size, data, info in entries(
                Reader(chunks(f, content)), lambda i, n, inf: False):
            dev, ino, mode, nlink = info
            if (mode & 0o170000) != 0o100000 or nlink < 2:
                continue
            if (dev, ino) not in first:
                first[(dev, ino)] = index
            elif WANTED.match(name):
                needed.add(first[(dev, ino)])
    f, content = open_content(path)

    def copy(index, name, info):
        return not only or index in needed or bool(WANTED.match(name))

    for index, header, name, size, data, info in entries(
            Reader(chunks(f, content)), copy):
        if data is None:
            continue
        out.write(header)
        out.write(name.encode("utf-8", "surrogateescape") + b"\0")
        out.write(data)
    # entries() ended after the trailer, which has no data.


main()
