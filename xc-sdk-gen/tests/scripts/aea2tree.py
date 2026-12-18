#!/usr/bin/env python3
# Extracts the SDKs of an Xcode .aea file to a directory: the first step of the
# reference for xc-sdk-gen, in the place of Apple's archiveutil (which exists
# only on macOS). It reads the segments with the reader in fixtures/aea.py and
# the Apple Archive records with its own small reader here, both separate from
# the C++ code of the tool, checks the SHA-256 of every segment, and writes the
# entries that gen_sdk_package.sh uses (the SDKs and the c++ and man
# directories of the toolchain), as directories, files and symbolic links. The
# Apple Archive has no times; the files get the time of the extraction.
#
# Usage: aea2tree.py <file.aea> <directory>

import mmap
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import aea  # noqa: E402

WANTED = re.compile(
    r"^[^/]+\.app/Contents/Developer/(Platforms/[^/]+\.platform/Developer/"
    r"SDKs/|Toolchains/XcodeDefault\.xctoolchain/usr/(include/c\+\+|lib/c\+\+|"
    r"share/man)/)")


def payload(data):
    """The decoded segments, in order; the SHA-256 of each is checked."""
    info, segments = aea.parse(data)
    for s in segments:
        plain = aea.decode(data, s)
        if plain is None:
            sys.exit("aea2tree.py: segment at %d is damaged" % s["offset"])
        yield plain


class Reader:
    def __init__(self, it):
        self.it = it
        self.buf = b""
        self.pos = 0

    def fill(self):
        if self.pos < len(self.buf):
            return True
        try:
            self.buf = next(self.it)
        except StopIteration:
            return False
        self.pos = 0
        return True

    def read(self, n):
        parts = []
        while n > 0 and self.fill():
            k = min(n, len(self.buf) - self.pos)
            parts.append(self.buf[self.pos:self.pos + k])
            self.pos += k
            n -= k
        return b"".join(parts)

    def skip(self, n):
        while n > 0 and self.fill():
            k = min(n, len(self.buf) - self.pos)
            self.pos += k
            n -= k


def records(reader, want):
    """(path, type, mode, link, data or None) of each record; the data is read
    only if want(path) is true."""
    while True:
        head = reader.read(6)
        if not head:
            return
        assert head[:4] == b"AA01", "not a record"
        length = struct.unpack("<H", head[4:])[0]
        body = reader.read(length - 6)
        fields = {}
        q = 0
        size = 0
        while q < len(body):
            key = body[q:q + 4].decode("latin1")
            q += 4
            kind = key[3]
            if kind in "1248":
                n = int(kind)
                value = int.from_bytes(body[q:q + n], "little")
                q += n
            elif kind == "P":
                n = struct.unpack_from("<H", body, q)[0]
                value = body[q + 2:q + 2 + n]
                q += 2 + n
            elif kind in "ABC":
                n = {"A": 2, "B": 4, "C": 8}[kind]
                value = int.from_bytes(body[q:q + n], "little")
                q += n
                size = value
            else:
                raise ValueError("field type " + kind)
            fields[key] = value
        path = fields["PATP"].decode("utf-8", "surrogateescape")
        data = None
        if want(path):
            data = reader.read(size)
        else:
            reader.skip(size)
        yield (path, chr(fields["TYP1"]), fields.get("MOD2", 0),
               fields.get("LNKP", b"").decode("utf-8", "surrogateescape"),
               data)


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: aea2tree.py <file.aea> <directory>")
    root = sys.argv[2]
    with open(sys.argv[1], "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        count = 0
        for path, kind, mode, link, content in records(
                Reader(payload(data)), lambda p: bool(WANTED.match(p))):
            if content is None:
                continue
            target = os.path.join(root, path)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            if kind == "D":
                os.makedirs(target, exist_ok=True)
                os.chmod(target, (mode & 0o7777) | 0o700)
            elif kind == "L":
                if os.path.lexists(target):
                    os.remove(target)
                os.symlink(link, target)
            else:
                if os.path.lexists(target):
                    os.remove(target)
                with open(target, "wb") as out:
                    out.write(content)
                os.chmod(target, (mode & 0o7777) | 0o600)
            count += 1
        print("aea2tree.py: %d entries" % count, file=sys.stderr)


main()
