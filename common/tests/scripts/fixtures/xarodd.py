# Test data for archive/xar: archives whose table of contents is written by
# hand here, with the elements and attributes that bsdtar and Apple's tools
# do not write: a missing or invalid number, directories nested too deep, a
# name in base64, an encoding that nobody knows, a checksum that lies outside
# of the archive. The table is the only thing that is wrong in them.

import base64
import hashlib
import struct
import zlib

from . import common


def archive(toc_text, heap_data=b"", digest_offset=0, digest_size=20,
            digest=True):
    packed = zlib.compress(toc_text.encode("utf-8"))
    heap = bytearray(bytes(digest_size))
    if digest:
        heap[:digest_size] = hashlib.sha1(packed).digest()
    heap += heap_data
    header = struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed),
                         len(toc_text.encode("utf-8")), 1)
    return header + packed + bytes(heap)


def toc(files, checksum='<checksum style="sha1"><offset>0</offset>'
        '<size>20</size></checksum>'):
    return ('<?xml version="1.0" encoding="UTF-8"?><xar><toc>%s%s</toc></xar>'
            % (checksum, files))


def file_element(name, data="", kind="file", children="", name_attr=""):
    name_part = "" if name is None else "<name%s>%s</name>" % (name_attr,
                                                                 name)
    return ('<file id="1">%s<type>%s</type>%s%s</file>' %
            (name_part, kind, data, children))


def data(length=4, offset=20, size=4, encoding="application/octet-stream"):
    parts = ["<length>%s</length>" % length] if length is not None else []
    if offset is not None:
        parts.append("<offset>%s</offset>" % offset)
    parts.append("<size>%s</size>" % size)
    parts.append('<encoding style="%s"/>' % encoding)
    return "<data>%s</data>" % "".join(parts)


def write(directory):
    m = common.Manifest(directory)
    payload = b"abcd"

    def add(name, text, **kw):
        m.add(name, "xar", archive(text, payload, **kw), b"")

    add("good", toc(file_element("file", data())))
    add("no-offset", toc(file_element("file", data(offset=None))))
    add("bad-number", toc(file_element("file", data(offset="12x"))))
    add("number-too-long", toc(file_element("file", data(offset="1" * 25))))
    add("number-too-large", toc(file_element("file",
                                             data(offset="9223372036854775808"
                                                  ))))
    add("no-name", toc(file_element(None, data())))
    add("empty-name", toc(file_element("", data())))
    add("base64-name", toc(file_element(
        base64.b64encode("café".encode("utf-8")).decode("ascii"),
        data(), name_attr=' enctype="base64"')))
    add("base64-invalid", toc(file_element("!!!!", data(),
                                            name_attr=' enctype="base64"')))
    add("unknown-encoding", toc(file_element(
        "file", data(encoding="application/x-unknown"))))
    add("encodings", toc(
        file_element("a", data(encoding="application/x-gzip")) +
        file_element("b", data(encoding="application/x-bzip2")) +
        file_element("c", data(encoding="application/x-xz")) +
        file_element("d", data(encoding="application/x-lzma")) +
        file_element("e", data(encoding="")) ))
    add("directory-with-children", toc(file_element(
        "dir", kind="directory", children=file_element(
            "sub", kind="directory", children=file_element(
                "file", data())))))
    deep = file_element("leaf", data())
    for i in range(253):
        deep = file_element("d%d" % i, kind="directory", children=deep)
    add("nested-too-deep", toc(deep))
    ok_deep = file_element("leaf", data())
    for i in range(252):
        ok_deep = file_element("d%d" % i, kind="directory", children=ok_deep)
    add("nested-deep-enough", toc(ok_deep))
    add("no-data", toc(file_element("file")))
    add("data-beyond-archive", toc(file_element(
        "file", data(length=1000, offset=1000))))
    add("checksum-beyond-archive", toc(
        file_element("file", data()),
        checksum='<checksum style="sha1"><offset>100000</offset>'
        '<size>20</size></checksum>'))
    add("checksum-overflow", toc(
        file_element("file", data()),
        checksum='<checksum style="sha1"><offset>9223372036854775807'
        '</offset><size>20</size></checksum>'))
    good = archive(toc(file_element("file", data())), payload)
    # The header size and the version one step beyond what is accepted.
    for name, at, fmt, value in (("header-size-27", 4, ">H", 27),
                                 ("version-0", 6, ">H", 0),
                                 ("version-2", 6, ">H", 2)):
        raw = bytearray(good)
        struct.pack_into(fmt, raw, at, value)
        m.add(name, "xar", bytes(raw), b"")
    # The digest is 20 bytes at 'offset' in the heap, which has 20 + 4 bytes:
    # 4 is the last place that fits, 5 is one byte beyond the archive.
    for name, offset in (("checksum-one-too-far", 5),
                         ("checksum-ends-at-the-end", 4)):
        add(name, toc(file_element("file", data()),
                      checksum='<checksum style="sha1"><offset>%d</offset>'
                      '<size>20</size></checksum>' % offset))
    add("not-a-toc", "<foo/>")
    add("no-toc-element", "<xar></xar>")
    # Table of contents that the XML reader refuses.
    add("xml-text", "not xml")
    add("xml-mismatch", "<xar><toc></xar>")
    add("xml-unterminated", "<xar><toc>")
    add("xml-entity", "<xar><toc>&bogus;</toc></xar>")
    add("xml-reference", "<xar><toc>&#xD800;</toc></xar>")
    add("xml-attribute", "<xar><toc a='1' a='2'/></xar>")
    add("xml-too-deep", "<a>" * 258 + "</a>" * 258)
    # One case for every other message of the XML reader.
    add("xml-name", "<xar><1/></xar>")
    add("xml-start-tag", "<xar><toc")
    add("xml-slash", "<xar><toc/ >")
    add("xml-space", "<xar><toc a='1'b='2'/></xar>")
    add("xml-equals", "<xar><toc a/></xar>")
    add("xml-quote", "<xar><toc a=1/></xar>")
    add("xml-unterminated-attribute", "<xar><toc a='1")
    add("xml-lt-attribute", "<xar><toc a='<'/></xar>")
    add("xml-end-tag", "<xar><toc></toc x></xar>")
    add("xml-comment", "<xar><!-- x")
    add("xml-pi", "<xar><?x")
    add("xml-cdata", "<xar><![CDATA[x")
    add("xml-doctype", "<!DOCTYPE a")
    add("xml-unterminated-entity", "<xar>&amp</xar>")
    add("xml-no-root", "<!-- c -->")
    add("xml-after-root", "<xar></xar><a/>")
    add("xml-after-root-open", "<xar/><")
    m.close()
