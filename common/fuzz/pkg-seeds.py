# pkg-seeds.py <out>: writes unsigned installer packages (XAR archives) to
# <out> as seeds for the targets "pkg" and "xar" and for pkgutil. The shapes
# are those of the tests of pkgutil: a flat component package (Bom,
# PackageInfo, Payload, Scripts at the top level) and a product archive
# (Distribution and a directory <name>.pkg for each component), with the
# payload as odc or newc cpio, gzip, xz, bzip2 and pbzx, a member that the
# XAR compresses, a hard link and damaged variants. The cpio and pbzx writers
# are those of the fixtures of the tests of common/.
import bz2
import gzip
import hashlib
import lzma
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tests", "scripts"))
from fixtures import cpio, pbzx  # noqa: E402

out = sys.argv[1]
os.makedirs(out, exist_ok=True)


def newc(entries):
    """A cpio archive in the new format (070701)."""
    data = bytearray()
    for index, e in enumerate(entries + [{"name": "TRAILER!!!", "mode": 0,
                                          "data": b""}]):
        name = e["name"].encode() + b"\0"
        fields = (e.get("ino", index + 1), e["mode"], 0, 0,
                  e.get("nlink", 1), 0, len(e["data"]), 0, 0, 0, 0,
                  len(name), 0)
        data += b"070701" + b"".join(b"%08X" % v for v in fields)
        data += name + bytes(-(110 + len(name)) % 4)
        data += e["data"] + bytes(-len(e["data"]) % 4)
    return bytes(data)


TREE = [
    {"name": ".", "mode": 0o40755, "data": b""},
    {"name": "./usr", "mode": 0o40755, "data": b""},
    {"name": "./usr/bin", "mode": 0o40755, "data": b""},
    {"name": "./usr/bin/tool", "mode": 0o100755, "data": b"#!/bin/sh\nexit 0\n",
     "mtime": 1700000000},
    {"name": "./usr/bin/link", "mode": 0o120777, "data": b"tool"},
    {"name": "./Applications", "mode": 0o40755, "data": b""},
    {"name": "./Applications/A.app", "mode": 0o40755, "data": b""},
    {"name": "./Applications/A.app/Info.plist", "mode": 0o100644,
     "data": b"<plist><dict/></plist>\n" * 20},
]
SCRIPTS = [
    {"name": ".", "mode": 0o40755, "data": b""},
    {"name": "./preinstall", "mode": 0o100755, "data": b"#!/bin/sh\nexit 0\n"},
    {"name": "./postinstall", "mode": 0o100755, "data": b"#!/bin/sh\nexit 0\n"},
]
# The same file twice with one inode: the data is with the first one only in
# the new format.
LINKED = TREE[:4] + [
    {"name": "./usr/bin/tool2", "mode": 0o100755, "data": b"",
     "nlink": 2, "ino": 99},
] + TREE[4:]
LINKED[3] = dict(LINKED[3], nlink=2, ino=99)


def wrap(kind, raw):
    if kind == "gzip":
        return gzip.compress(raw, 6, mtime=0)
    if kind == "xz":
        return lzma.compress(raw, format=lzma.FORMAT_XZ)
    if kind == "bzip2":
        return bz2.compress(raw)
    if kind == "pbzx":
        return pbzx.stream(pbzx.chunk_bytes(raw, 64))
    return raw


def sha1(data):
    return hashlib.sha1(data).hexdigest()


class Member:
    def __init__(self, name, data, kind="file", encoding=None, children=(),
                 link=None):
        self.name, self.data, self.kind = name, data, kind
        self.encoding, self.children, self.link = encoding, children, link


def build(members, trailer=b""):
    """A XAR archive of the members (nested for directories): the heap starts
    with the SHA-1 of the compressed table, then the data."""
    heap = bytearray(20)
    counter = [0]

    def element(m):
        counter[0] += 1
        fid = counter[0]
        link = ' link="%s"' % m.link if m.link else ""
        text = '<file id="%d"><name>%s</name><type%s>%s</type>' % (
            fid, m.name, link, m.kind)
        text += "<mode>0644</mode>" if m.kind == "file" else "<mode>0755</mode>"
        if m.kind == "file" and m.data is not None:
            packed = zlib.compress(m.data) if m.encoding == "zlib" else m.data
            style = ("application/x-gzip" if m.encoding == "zlib"
                     else "application/octet-stream")
            text += ("<data><length>%d</length><offset>%d</offset>"
                     "<size>%d</size><encoding style=\"%s\"/>"
                     "<extracted-checksum style=\"sha1\">%s</extracted-checksum>"
                     "<archived-checksum style=\"sha1\">%s</archived-checksum>"
                     "</data>" % (len(packed), len(heap), len(m.data), style,
                                  sha1(m.data), sha1(packed)))
            heap.extend(packed)
        for child in m.children:
            text += element(child)
        return text + "</file>"

    files = "".join(element(m) for m in members)
    toc = ('<?xml version="1.0" encoding="UTF-8"?>\n<xar><toc>'
           "<creation-time>2026-01-01T00:00:00</creation-time>"
           '<checksum style="sha1"><offset>0</offset><size>20</size>'
           "</checksum>" + files + "</toc></xar>").encode()
    packed = zlib.compress(toc)
    heap[:20] = hashlib.sha1(packed).digest()
    header = struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed), len(toc), 1)
    return header + packed + bytes(heap) + trailer


def component(payload, scripts=None, bom_encoding="zlib"):
    members = [Member("Bom", b"BOMStore" + bytes(range(64)),
                      encoding=bom_encoding),
               Member("PackageInfo",
                      b'<pkg-info format-version="2" identifier="a.b"/>'),
               Member("Payload", payload)]
    if scripts is not None:
        members.append(Member("Scripts", scripts))
    return members


def write(name, data):
    with open(os.path.join(out, name), "wb") as f:
        f.write(data)


odc = cpio.odc(TREE)
scripts = wrap("gzip", cpio.odc(SCRIPTS))
for kind in ("none", "gzip", "xz", "bzip2", "pbzx"):
    write("component-odc-%s.pkg" % kind,
          build(component(wrap(kind, odc), scripts)))
    write("component-newc-%s.pkg" % kind,
          build(component(wrap(kind, newc(TREE)), scripts)))
write("component-linked.pkg", build(component(newc(LINKED))))
write("component-no-scripts.pkg", build(component(odc)))

product = [
    Member("Distribution", b'<installer-gui-script minSpecVersion="1">'
           b'<pkg-ref id="a.b"/><choices-outline><line choice="c"/>'
           b'</choices-outline></installer-gui-script>'),
    Member("Resources", None, "directory",
           children=[Member("background.png", b"\x89PNG\r\n\x1a\n")]),
    Member("one.pkg", None, "directory",
           children=component(wrap("gzip", odc), scripts)),
    Member("two.pkg", None, "directory",
           children=component(wrap("pbzx", newc(TREE)))),
    Member("original", b"data", encoding=None, link="original",
           kind="hardlink"),
]
write("product.pkg", build(product))
# One more level of directories: not a component, so no Payload in it.
write("product-nested.pkg", build([
    Member("a", None, "directory", children=[
        Member("b.pkg", None, "directory", children=component(odc)),
        Member("Payload", odc)])]))

# Damaged: a cpio archive without its trailer, a payload that is not a
# stream, one that is cut, a table that is shorter than the heap.
write("damaged-no-trailer.pkg", build(component(odc[:len(odc) - 80])))
write("damaged-not-cpio.pkg", build(component(b"hello, this is not cpio")))
write("damaged-cut-gzip.pkg", build(component(wrap("gzip", odc)[:40])))
write("damaged-cut-xz.pkg", build(component(wrap("xz", odc)[:50])))
write("damaged-trailer.pkg", build(component(odc), trailer=b"x" * 33))
