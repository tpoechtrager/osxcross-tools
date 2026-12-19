# Test data for the metadata of the entries of archive/xar: permissions,
# owner, times, link targets, hard links and signatures in the table of
# contents. The archives are written by hand, and the expected values are
# computed here (the times with calendar.timegm), not by the code that is
# tested.
#
#   <case>.in    the XAR archive
#   <case>.out   one line for each entry in document order, separated by
#                tabs: path, type, link attribute of the type, mode (octal),
#                uid, gid, user, group, mtime, type of the link, target of the
#                link, signature styles (only in the first line, separated by
#                commas). "-" stands for a missing or invalid value.

import calendar
import hashlib
import struct
import time
import zlib

from . import common

def entry(fid, name, kind, type_link=None, mode=None, uid=None, gid=None,
          user=None, group=None, mtime=None, link=None, link_type=None,
          data=None):
    text = ['<file id="%d"><name>%s</name>' % (fid, name)]
    if type_link is None:
        text.append("<type>%s</type>" % kind)
    else:
        text.append('<type link="%s">%s</type>' % (type_link, kind))
    if link is not None:
        text.append('<link type="%s">%s</link>' % (link_type, link))
    for tag, value in (("mode", mode), ("uid", uid), ("gid", gid),
                       ("user", user), ("group", group), ("mtime", mtime)):
        if value is not None:
            text.append("<%s>%s</%s>" % (tag, value, tag))
    return text, data


def expected_time(text):
    if text is None:
        return "-"
    try:
        stamp = text[:-1] if text.endswith("Z") else text
        tm = time.strptime(stamp, "%Y-%m-%dT%H:%M:%S")
    except ValueError:
        return "-"
    return str(calendar.timegm(tm))


def number(text, base, octal=False):
    """The value of a field that holds digits of 'base' and fits into 32
    bits, in decimal, or in octal if 'octal'; else "-"."""
    if text is None or not text.isdigit():
        return "-"
    try:
        value = int(text, base)
    except ValueError:
        return "-"
    if value >= 1 << 32:
        return "-"
    return "%o" % value if octal else str(value)


def build(items, signature_styles=()):
    """items: a list of (element text list, children) trees written as
    <file> elements; the data is appended to the heap in order."""
    heap = bytearray(20)
    lines = []

    def emit(node):
        parts, data, children, expect = node
        out = list(parts)
        if data is not None:
            out.append("<data><length>%d</length><offset>%d</offset>"
                       "<size>%d</size><encoding style=\"application/"
                       "octet-stream\"/><extracted-checksum style=\"sha1\">"
                       "%s</extracted-checksum></data>" %
                       (len(data), len(heap), len(data),
                        hashlib.sha1(data).hexdigest()))
            heap.extend(data)
        for child in children:
            out.extend(emit(child))
        out.append("</file>")
        return out

    toc = ['<?xml version="1.0" encoding="UTF-8"?><xar><toc>'
           '<checksum style="sha1"><offset>0</offset><size>20</size>'
           "</checksum>"]
    for style in signature_styles:
        tag = "x-signature" if style == "CMS" else "signature"
        toc.append('<%s style="%s"><offset>20</offset><size>0</size></%s>' %
                   (tag, style, tag))
    for node in items:
        toc.extend(emit(node))
    toc.append("</toc></xar>")
    text = "".join(toc).encode("utf-8")
    packed = zlib.compress(text)
    heap[:20] = hashlib.sha1(packed).digest()
    header = struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed), len(text), 1)
    return header + packed + bytes(heap)


def node(fid, name, kind, children=(), **kw):
    parts, data = entry(fid, name, kind, **{k: v for k, v in kw.items()
                                            if k != "data"})
    return parts, kw.get("data"), list(children), kw


def expected(items, prefix="", styles=()):
    lines = []

    def walk(nodes, base):
        for parts, data, children, kw in nodes:
            text = parts[0].split("<name>")[1].split("</name>")[0]
            path = base + text
            kind = parts[1].split(">")[1].split("<")[0]
            lines.append("\t".join([
                path, kind, kw.get("type_link") or "-",
                number(kw.get("mode"), 8, octal=True),
                number(kw.get("uid"), 10), number(kw.get("gid"), 10),
                kw.get("user") or "-", kw.get("group") or "-",
                expected_time(kw.get("mtime")), kw.get("link_type") or "-",
                kw.get("link") or "-",
                (",".join(styles) or "-") if not lines else "-"]))
            walk(children, path + "/")

    walk(items, prefix)
    return ("\n".join(lines) + "\n").encode("utf-8")


def write(directory):
    m = common.Manifest(directory)
    tree = [
        node(1, "d", "directory", mode="0750", uid="1000", gid="100",
             user="bob", group="staff", mtime="2020-02-29T12:34:56Z",
             children=[
                 node(2, "a.txt", "file", mode="0644", uid="1000", gid="100",
                      mtime="2038-01-19T03:14:08Z", data=b"hello\n"),
                 node(3, "l", "symlink", mode="0777", link="a.txt",
                      link_type="file"),
                 node(4, "h", "hardlink", type_link="5", mode="0644"),
             ]),
        node(5, "o", "hardlink", type_link="original", mode="4755",
             uid="0", gid="0", user="root", group="wheel",
             mtime="1970-01-01T00:00:00Z", data=b"x"),
        node(6, "bare", "file", data=b""),
        node(7, "odd", "file", mode="0x9", uid="-1", gid="99999999999",
             mtime="yesterday", data=b"y"),
        node(8, "old", "file", mode="0100644", mtime="1969-12-31T23:59:59",
             data=b"z"),
    ]
    m.add("meta", "xar", build(tree, ("RSA", "CMS")),
          expected(tree, styles=("RSA", "CMS")))
    plain = [node(1, "only", "file", data=b"q")]
    m.add("meta-unsigned", "xar", build(plain), expected(plain))
    m.close()
