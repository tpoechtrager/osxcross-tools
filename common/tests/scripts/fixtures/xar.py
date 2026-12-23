# Test data for archive/xar: archives that bsdtar writes (all of its
# compressions), archives that a small writer here makes in the shapes of
# Xcode's .xip files (the single line table with a signature, Xcode 8's
# indented table with bytes after the heap), and damaged archives.
#
# For an archive the expected result is a listing, which is read from the
# table of contents with ElementTree (not by the code that is tested):
#
#   <path> TAB <type> TAB <encoding> TAB <offset> TAB <length> TAB <size>
#       TAB <data file>
#
# 'data file' is the name of a file in the directory with the decoded
# content of the entry, "-" for an entry without data, "!range" for data
# that lies outside of the archive.

import base64
import bz2
import hashlib
import lzma
import os
import random
import shutil
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zlib

from . import common

STYLES = {"application/octet-stream": "STORED", "application/x-gzip": "ZLIB",
          "application/x-bzip2": "BZIP2", "application/x-xz": "XZ",
          "application/x-lzma": "LZMA"}


def decode(style, data):
    if style in (None, "application/octet-stream"):
        return data
    if style == "application/x-gzip":
        return zlib.decompress(data)
    if style == "application/x-bzip2":
        return bz2.decompress(data)
    if style == "application/x-xz":
        return lzma.decompress(data, format=lzma.FORMAT_XZ)
    if style == "application/x-lzma":
        return lzma.decompress(data, format=lzma.FORMAT_ALONE)
    raise ValueError(style)


def read_toc(archive):
    magic, size, version, length, ulength, alg = struct.unpack(
        ">4sHHQQI", archive[:28])
    toc = zlib.decompress(archive[size:size + length])
    assert len(toc) == ulength
    return ET.fromstring(toc), size + length


def listing(archive, m, case):
    """The expected listing of a good archive; writes the data files."""
    root, heap = read_toc(archive)
    lines = []

    def walk(parent, prefix):
        for node in parent.findall("file"):
            element = node.find("name")
            text = element.text
            if element.get("enctype") == "base64":
                text = base64.b64decode(text).decode("utf-8")
            path = prefix + text
            kind = node.find("type").text
            data = node.find("data")
            if data is None:
                lines.append("\t".join([path, kind, "STORED", "-", "-", "-",
                                        "-"]))
            else:
                offset = int(data.find("offset").text)
                length = int(data.find("length").text)
                size = int(data.find("size").text)
                enc = data.find("encoding")
                style = enc.get("style") if enc is not None else None
                name = "-"
                if heap + offset + length > len(archive):
                    name = "!range"
                else:
                    content = decode(style, archive[heap + offset:
                                                    heap + offset + length])
                    assert len(content) == size
                    name = "%s.%s.data" % (case, node.get("id"))
                    with open(os.path.join(m.directory, name), "wb") as f:
                        f.write(content)
                lines.append("\t".join([
                    path, kind, STYLES.get(style or
                                           "application/octet-stream",
                                           "UNKNOWN_ENCODING"),
                    str(offset), str(length), str(size), name]))
            walk(node, path + "/")

    walk(root.find("toc"), "")
    return ("\n".join(lines) + "\n").encode("utf-8")


def make_tree(root):
    os.makedirs(os.path.join(root, "sub", "deeper"))
    files = {
        "a.txt": b"hello\n",
        "empty": b"",
        "café €.txt": b"unicode name\n",
        "with space.txt": common.text_bytes("sp", 3000),
        "sub/b.bin": common.random_bytes("b", 100000),
        "sub/deeper/c.txt": common.text_bytes("c", 50000),
    }
    for name, data in files.items():
        with open(os.path.join(root, name), "wb") as f:
            f.write(data)
    os.symlink("a.txt", os.path.join(root, "link"))


def bsdtar_cases(m):
    tool = shutil.which("bsdtar")
    if not tool:
        return
    with tempfile.TemporaryDirectory() as work:
        tree = os.path.join(work, "tree")
        os.mkdir(tree)
        make_tree(tree)
        for comp in ("none", "gzip", "bzip2", "xz", "lzma"):
            out = os.path.join(work, comp + ".xar")
            p = subprocess.run([tool, "--format", "xar", "--options",
                                "xar:compression=" + comp, "-cf", out, "-C",
                                tree, "."], stderr=subprocess.PIPE)
            if p.returncode != 0:
                continue
            archive = open(out, "rb").read()
            add(m, "bsdtar-" + comp, archive)


def add(m, case, archive):
    m.add(case, "xar", archive, listing(archive, m, case))


def build(entries, pretty=False, signature=False, trailer=b"",
          metadata="bzip2", toc_digest="sha1"):
    """A XAR archive in the shape of an .xip: 'entries' is a list of
    (name, data) which are stored without encoding, except 'Metadata' which
    is compressed as Xcode does."""
    heap = bytearray()
    # The digest of the compressed table is put here at the end.
    bad = toc_digest.endswith("-bad")
    toc_digest = toc_digest.replace("-bad", "")
    digest_size = {"sha1": 20, "sha256": 32, "md5": 16}.get(toc_digest, 20)
    heap += bytes(digest_size)
    sig = b""
    if signature:
        sig = bytes(256)
        heap += sig
    files = []
    for i, (name, data) in enumerate(reversed(entries)):
        style = "application/octet-stream"
        packed = data
        if name == "Metadata":
            if metadata == "bzip2":
                style, packed = "application/x-bzip2", bz2.compress(data)
            else:
                style, packed = "application/x-gzip", zlib.compress(data)
        files.append((i + 1, name, style, len(heap), packed, len(data)))
        heap += packed
    toc = ['<?xml version="1.0" encoding="UTF-8" standalone="yes"?>',
           "<xar><toc><creation-time>2026-11-30T07:17:25</creation-time>",
           '<checksum style="%s"><offset>0</offset><size>%d</size>'
           "</checksum>" % (toc_digest if toc_digest != "none" else "sha1",
                            digest_size)]
    if signature:
        cert = "A" * 76 + "\n"
        toc.append('<signature style="RSA"><offset>20</offset><size>256'
                   '</size><KeyInfo xmlns="http://www.w3.org/2000/09/xmldsig'
                   '#"><X509Data><X509Certificate>%s</X509Certificate>'
                   "</X509Data></KeyInfo></signature>" % (cert * 5))
    for fid, name, style, offset, packed, size in files:
        toc.append(
            '<file id="%d"><data><length>%d</length><encoding style="%s">'
            "</encoding><offset>%d</offset><size>%d</size>"
            '<extracted-checksum style="sha1">%s</extracted-checksum>'
            '<archived-checksum style="sha1">%s</archived-checksum></data>'
            "<FinderCreateTime><nanoseconds>0</nanoseconds>"
            "<time>1900-01-00T00:57:36</time></FinderCreateTime>"
            "<group>wheel</group><gid>0</gid><user>root</user><uid>0</uid>"
            "<mode>0644</mode><type>file</type><name>%s</name></file>" %
            (fid, len(packed), style, offset, size, "0" * 40, "1" * 40, name))
    toc.append("</toc></xar>")
    text = "".join(toc)
    if pretty:
        import xml.dom.minidom
        text = xml.dom.minidom.parseString(text).toprettyxml(
            indent=" ", encoding="UTF-8").decode("utf-8")
    packed_toc = zlib.compress(text.encode("utf-8"))
    header = struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed_toc),
                         len(text.encode("utf-8")), 1)
    if toc_digest in ("sha1", "sha256"):
        heap[:digest_size] = hashlib.new(toc_digest, packed_toc).digest()

    if bad:
        heap[:digest_size] = bytes(range(digest_size))
    return header + packed_toc + bytes(heap) + trailer


def synthetic_cases(m):
    content = common.random_bytes("content", 300000)
    meta = (b'<?xml version="1.0" encoding="UTF-8"?><plist version="1.0">'
            b"<dict><key>Version</key><integer>1</integer></dict></plist>")
    entries = [("Content", content), ("Metadata", meta)]
    add(m, "xip-single-line", build(entries, signature=True))
    add(m, "xip-pretty", build(entries, pretty=True, signature=True,
                               metadata="gzip"))
    add(m, "xip-trailing-bytes",
        build(entries, pretty=True, signature=True, metadata="gzip",
              trailer=common.random_bytes("trailer", 2905)))
    add(m, "xip-no-signature", build(entries))
    add(m, "xip-empty-content", build([("Content", b""), ("Metadata", meta)]))
    add(m, "no-content", build([("Metadata", meta)]))
    # The digest of the table: SHA-256 is checked as well, MD5 is not.
    add(m, "xip-toc-sha256", build(entries, toc_digest="sha256"))
    add(m, "xip-toc-md5", build(entries, toc_digest="md5"))
    rnd = random.Random("xar-bad")
    good = build(entries, signature=True)
    magic, size, version, length, ulength, alg = struct.unpack(
        ">4sHHQQI", good[:28])
    toc = zlib.decompress(good[28:28 + length])
    heap = good[28 + length:]

    def hdr(**kw):
        values = dict(magic=magic, size=size, version=version, length=length,
                      ulength=ulength, alg=alg)
        values.update(kw)
        return struct.pack(">4sHHQQI", values["magic"], values["size"],
                           values["version"], values["length"],
                           values["ulength"], values["alg"])

    def changed(old, new):
        assert old in toc, old
        return toc.replace(old, new)

    def with_toc(text, **kw):
        packed = zlib.compress(text)
        return struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed),
                           kw.get("ulength", len(text)), 1) + packed + heap

    bad = {
        "empty": b"",
        "short": good[:20],
        "bad-magic": hdr(magic=b"xaR!") + good[28:],
        "header-size-too-small": hdr(size=27) + good[28:],
        "version-2": hdr(version=2) + good[28:],
        "toc-length-too-large": hdr(length=len(good)) + good[28:],
        "toc-uncompressed-too-large": hdr(ulength=1 << 40) + good[28:],
        "toc-uncompressed-wrong": hdr(ulength=ulength + 1) + good[28:],
        "toc-cut": good[:28 + length // 2],
        "toc-checksum-sha1-wrong": build(entries, toc_digest="sha1-bad"),
        "toc-checksum-sha256-wrong": build(entries, toc_digest="sha256-bad"),
        "toc-not-zlib": good[:28] + bytes(rnd.getrandbits(8)
                                          for _ in range(length)) + heap,
        "toc-not-xml": with_toc(b"this is not xml"),
        "toc-not-xar": with_toc(b"<plist><dict/></plist>"),
        "toc-no-toc": with_toc(b"<xar><other/></xar>"),
        "file-without-name": with_toc(
            b"<xar><toc><file id=\"1\"><type>file</type></file></toc></xar>"),
        "offset-not-a-number": with_toc(changed(b"<offset>276</offset>",
                                                    b"<offset>2x</offset>")),
        "length-negative": with_toc(changed(b"<length>300000",
                                                b"<length>-300000")),
        "length-huge": with_toc(changed(b"<length>300000",
                                            b"<length>99999999999999999999")),
        "size-missing": with_toc(changed(b"<size>300000</size>", b"")),
    }
    for name, data in bad.items():
        m.add("invalid-" + name, "xar", data, None)
    # Opens, but the data is not inside the archive.
    add(m, "data-beyond-the-end", build(entries, signature=True)[:-1000])


def write(directory):
    m = common.Manifest(directory)
    bsdtar_cases(m)
    synthetic_cases(m)
    m.close()
