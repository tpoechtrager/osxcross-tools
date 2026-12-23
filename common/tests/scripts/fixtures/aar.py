# Test data for archive/aar: Apple Archive streams that a small writer here
# makes in the shape of the payload of Xcode_27.3.aea (see FINDINGS-AEA.md),
# with some fields that the Xcode file does not have, and damaged ones. The
# expected result is a listing that a second, separate reader in this file
# makes from the bytes (parse() below, which also reads the real payload,
# tests/scripts/aar-list.py):
#
#   <header offset> TAB <data offset> TAB <size> TAB <type> TAB
#   <mode in octal> TAB <uid> TAB <gid> TAB <mtime or -> TAB <path> TAB
#   <link target> TAB <hard link cluster or -> TAB <1 if there is a DAT field,
#   else 0>
#
# and ends with the line "end <length of the stream>". The test compares the
# data with the bytes of the stream at <data offset>.

import os
import struct

from . import common


def record(fields):
    """A record from a list of (key, value bytes) with the values already
    in the layout of their type."""
    body = b"".join(key.encode("ascii") + value for key, value in fields)
    return b"AA01" + struct.pack("<H", 6 + len(body)) + body


def u(key, value):
    width = int(key[3])
    return key, value.to_bytes(width, "little")


def p(key, text):
    raw = text if isinstance(text, bytes) else text.encode("utf-8")
    return key, struct.pack("<H", len(raw)) + raw


def blob(size):
    """The DAT field of the size, in the smallest type that holds it, as
    the Xcode file does."""
    if size < 1 << 16:
        return "DATA", struct.pack("<H", size)
    return "DATB", struct.pack("<I", size)


def parse(data):
    """Reads a stream. Returns the entries (dicts) and the end offset.
    Raises ValueError if it is not valid."""
    entries = []
    pos = 0
    while pos < len(data):
        if data[pos:pos + 4] != b"AA01" or len(data) - pos < 6:
            raise ValueError("record at %d" % pos)
        length = struct.unpack_from("<H", data, pos + 4)[0]
        if length < 6 or pos + length > len(data):
            raise ValueError("length at %d" % pos)
        e = {"header": pos, "data": pos + length, "size": 0, "mode": 0,
             "uid": 0, "gid": 0, "mtime": None, "link": b"", "path": None,
             "type": None, "cluster": None, "has_data": 0}
        at = pos + 6
        end = pos + length
        seen = set()
        skip = {"before": 0, "after": 0}
        while at < end:
            key = data[at:at + 4].decode("latin1")
            at += 4
            kind = key[3]
            if kind in "1248":
                width = int(kind)
                value = int.from_bytes(data[at:at + width], "little")
                at += width
            elif kind == "P":
                n = struct.unpack_from("<H", data, at)[0]
                value = data[at + 2:at + 2 + n]
                at += 2 + n
            elif kind == "T":
                value = struct.unpack_from("<qI", data, at)
                at += 12
            elif kind == "S":
                value = (struct.unpack_from("<q", data, at)[0], 0)
                at += 8
            elif kind in "FGHIJ":
                value = None
                at += {"F": 4, "G": 20, "H": 32, "I": 48, "J": 64}[kind]
            elif kind in "ABC":
                width = {"A": 2, "B": 4, "C": 8}[kind]
                value = int.from_bytes(data[at:at + width], "little")
                at += width
                if key[:3] != "DAT":
                    skip["after" if "DATA" in seen or "DATB" in seen or
                         "DATC" in seen else "before"] += value
            else:
                raise ValueError("type %r" % kind)
            if at > end:
                raise ValueError("cut field")
            if key in seen:
                raise ValueError("duplicate")
            seen.add(key)
            if key == "TYP1":
                e["type"] = value
            elif key == "PATP":
                e["path"] = value
            elif key == "LNKP":
                e["link"] = value
            elif key[:3] == "UID" and kind in "1248":
                e["uid"] = value
            elif key[:3] == "GID" and kind in "1248":
                e["gid"] = value
            elif key[:3] == "MOD" and kind in "1248":
                e["mode"] = value
            elif key in ("MTMS", "MTMT"):
                e["mtime"] = value
            elif key[:3] == "DAT":
                e["size"] = value
                e["has_data"] = 1
            elif key[:3] == "HLC" and kind in "1248":
                e["cluster"] = value
        # The first record of "aa archive -d dir" is the directory itself:
        # type D and an empty path.
        if e["type"] is None or e["path"] is None or (
                not e["path"] and e["type"] != ord("D")):
            raise ValueError("no type or path")
        for name in ("uid", "gid", "mode"):
            if e[name] > 0xffffffff:
                raise ValueError(name)
        if not e["has_data"]:
            skip = {"before": 0, "after": skip["before"]}
        e["data"] += skip["before"]
        pos = e["data"] + e["size"] + skip["after"]
        if pos > len(data):
            raise ValueError("data cut")
        entries.append(e)
    return entries, pos


def listing(data):
    entries, end = parse(data)
    lines = []
    for e in entries:
        mtime = "-" if e["mtime"] is None else "%d.%d" % e["mtime"]
        lines.append("\t".join(str(x) for x in (
            e["header"], e["data"], e["size"], chr(e["type"]),
            "%o" % e["mode"], e["uid"], e["gid"], mtime,
            e["path"].decode("utf-8"), e["link"].decode("utf-8"),
            "-" if e["cluster"] is None else e["cluster"], e["has_data"])))
    lines.append("end %d" % end)
    return ("\n".join(lines) + "\n").encode("utf-8")


def directory(path, mode=0o40755):
    return record([u("TYP1", ord("D")), p("PATP", path), u("UID1", 0),
                   u("GID1", 0), u("MOD2", mode)])


def symlink(path, target, mode=0o120755):
    return record([u("TYP1", ord("L")), p("PATP", path), p("LNKP", target),
                   u("UID1", 0), u("GID1", 0), u("MOD2", mode)])


def regular(path, content, mode=0o100644):
    """A file as Xcode_27.3.aea has it: DATA or DATB, then FLG1 and AFT1."""
    return record([u("TYP1", ord("F")), p("PATP", path), u("UID1", 0),
                   u("GID1", 0), u("MOD2", mode), blob(len(content)),
                   u("FLG1", 0x20), u("AFT1", 0x0e)]) + content


def xcode_stream():
    """A stream in the order of the Xcode file: sorted by the bytes of the
    path, a parent before its children."""
    items = []
    items.append((b"Xcode.app", directory("Xcode.app")))
    items.append((b"Xcode.app/Contents", directory("Xcode.app/Contents")))
    base = "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer"
    sdks = base + "/SDKs"
    for path in ("Xcode.app/Contents/Developer", base[:-10], base, sdks,
                 sdks + "/MacOSX.sdk", sdks + "/MacOSX.sdk/usr",
                 sdks + "/MacOSX.sdk/usr/include",
                 sdks + "/MacOSX.sdk/usr/include/c++",
                 sdks + "/MacOSX.sdk/usr/include/c++/v1"):
        items.append((path.encode(), directory(path)))
    files = {
        "usr/include/c++/v1/version": common.text_bytes("v", 3000),
        "usr/include/stdio.h": common.text_bytes("s", 70000),
        "usr/include/empty.h": b"",
        "usr/include/a b.h": b"x",
        "usr/include/café.h": b"utf-8",
        "SDKSettings.json": common.text_bytes("j", 8067),
        "big.bin": common.random_bytes("big", 300000),
        "limit-65535.bin": common.random_bytes("l1", 65535),
        "limit-65536.bin": common.random_bytes("l2", 65536),
    }
    for name, content in files.items():
        path = sdks + "/MacOSX.sdk/" + name
        items.append((path.encode(), regular(path, content)))
    path = sdks + "/MacOSX.sdk/" + "d" * 150 + "/" + "e" * 120 + "/f"
    items.append((path.encode(), regular(path, b"a path of 273 bytes")))
    for name, target in (("MacOSX27.3.sdk", "MacOSX.sdk"),
                         ("MacOSX.sdk/usr/lib-link", "../x" * 40)):
        path = sdks + "/" + name
        items.append((path.encode(), symlink(path, target)))
    path = sdks + "/MacOSX.sdk/exec"
    items.append((path.encode(), regular(path, b"\xcf\xfa\xed\xfe",
                                         0o100755)))
    path = sdks + "/MacOSX.sdk/readonly"
    items.append((path.encode(), regular(path, b"ro", 0o100444)))
    items.sort(key=lambda item: item[0])
    return b"".join(item[1] for item in items)


def write(directory_name):
    m = common.Manifest(directory_name)

    def good(name, data):
        m.add(name, "aar", data, listing(data))

    good("xcode-shape", xcode_stream())
    good("empty-stream", b"")
    good("small", directory("a") + directory("a/b") +
         regular("a/b/empty", b"") + regular("a/b/one", b"1") +
         symlink("a/b/link", "one") + regular("a/b/hundred", bytes(range(100))) +
         directory("c"))

    # The first records of Xcode_27.3.aea, byte for byte, and a file record
    # with the shape of its first file (DATB, FLG1, AFT1).
    real = bytes.fromhex(
        "41413031" "2a00" "54595031" "44" "50415450" "0900" +
        b"Xcode.app".hex() + "55494431" "00" "47494431" "00" "4d4f4432" "ed41")
    assert real == directory("Xcode.app")
    path = "Xcode.app/Contents/Frameworks/X.framework/Versions/A/X"
    shape = bytes.fromhex(
        "41413031d700" "54595031" "46" "50415450" "a400") + \
        (path + "Q" * (0xa4 - len(path))).encode() + bytes.fromhex(
        "55494431" "00" "47494431" "00" "4d4f4432" "ed81"
        "44415442" "c0480400" "464c4731" "20" "41465431" "0e")
    assert len(shape) == 0xd7
    good("real-shape", real + shape + b"\xcf\xfa\xed\xfe" *
         (0x448c0 // 4))

    # Fields that the Xcode file does not have, in other orders.
    extra = (
        record([u("TYP1", ord("F")), p("PATP", "all/fields"),
                ("MTMT", struct.pack("<qI", 1700000000, 123456789)),
                u("UID4", 501), u("GID2", 20), u("MOD4", 0o100600),
                ("DATC", struct.pack("<Q", 5)), u("XYZ8", 1 << 63),
                p("XATP", b"\0\1\2\3"), ("CTMT", bytes(12)),
                u("FLG1", 3)]) + b"hello" +
        record([p("PATP", "reordered"), u("MOD1", 0o77), u("GID8", 7),
                u("UID2", 300), u("TYP1", ord("D"))]) +
        record([u("TYP1", ord("L")), p("LNKP", "x"), p("PATP", "link"),
                ("MTMT", struct.pack("<qI", -5, 0))]) +
        record([u("TYP1", ord("F")), p("PATP", "a-blob"),
                ("DATA", struct.pack("<H", 3))]) + b"abc" +
        record([u("TYP1", ord("F")), p("PATP", "zero-blob"),
                ("DATA", struct.pack("<H", 0))]) +
        record([u("TYP1", ord("F")), p("PATP", "no-blob")]) +
        record([u("TYP1", ord("P")), p("PATP", "fifo")]) +
        record([u("TYP1", ord("F")), p("PATP", "b-blob"),
                ("DATB", struct.pack("<I", 4))]) + b"wxyz"
    )
    good("other-fields", extra)

    # Two archives of macOS 26, byte for byte. The first is "aa archive -a raw
    # -include-field sh1,sh2,cks" of a directory with two hard links, one of
    # them with an extended attribute, a file with an ACL and a symbolic link:
    # MTMS, MTMT, CKSF, SH1G, SH2H, and XATA and ACLA after DATA.
    good("aa-fields", bytes.fromhex(
        "414130313f00545950314450415450000055494432f60147494431144d4f4432ed"
        "01464c47310043544d53d2029649000000004d544d53d202964900000000414130"
        "31950054595031465041545001006655494432f60147494431144d4f4432a40146"
        "4c47310043544d53d2029649000000004d544d53d202964900000000434b5346d6"
        "8b54425348314703cfd743661f07975fa2f1220c5194cbaff4845153483248edea"
        "aff3f1774ad2888673770c6d64097e391bc362d7d6fb34982ddf0efd18cb444154"
        "410400584154410c00484c4331006162630a0c000000757365722e6b0076414130"
        "31950054595031465041545001006755494432f60147494431144d4f4432a40146"
        "4c47310043544d53d2029649000000004d544d53d202964900000000434b5346d6"
        "8b54425348314703cfd743661f07975fa2f1220c5194cbaff4845153483248edea"
        "aff3f1774ad2888673770c6d64097e391bc362d7d6fb34982ddf0efd18cb444154"
        "410400584154410c00484c4331006162630a0c000000757365722e6b0076414130"
        "31980054595031465041545001006e55494432f60147494431144d4f4432a40146"
        "4c47310043544d54d2029649000000000065cd1d4d544d54d20296490000000000"
        "65cd1d434b5346c627ef9b53483147ab0680a89434e6411d9838b675ea87c2c11c"
        "379e53483248a4fb621495a0122493b2203591c448903c472e306a1ede54fabad8"
        "29e01075c044415441020041434c411e006e0a1e00000044000000000000000000"
        "200000000000004765766572796f6e65414130314700545950314c504154500100"
        "734c4e4b5001006655494432f60147494431144d4f4432ed01464c47310043544d"
        "53d2029649000000004d544d53d202964900000000"))
    # "aa convert -a raw" of a newc cpio archive of the same directory without
    # the symbolic link: of the hard links only the second has DATA.
    good("aa-convert", bytes.fromhex(
        "41413031380054595031465041545003002e2f664d4f4432a4014d544d53d20296"
        "4900000000494e4f3452bd69004e4c4b3102484c433100414130313e0054595031"
        "465041545003002e2f674d4f4432a4014d544d53d202964900000000494e4f3452"
        "bd69004e4c4b3102484c4331004441544104006162630a41413031390054595031"
        "465041545003002e2f6e4d4f4432a4014d544d53d202964900000000494e4f3456"
        "bd69004e4c4b31014441544102006e0a"))

    # Hard link clusters of every width. A link with no DAT field, one with
    # data and one with an empty DAT.
    good("hard-links", b"".join(
        record([u("TYP1", ord("F")), p("PATP", "link%d" % width),
                u("HLC%d" % width, value)])
        for width, value in ((1, 0), (2, 1), (4, 1 << 31), (8, (1 << 64) - 1)))
        + record([u("TYP1", ord("F")), p("PATP", "data"), u("HLC2", 1),
                  ("DATA", struct.pack("<H", 4))]) + b"data" +
        record([u("TYP1", ord("F")), p("PATP", "empty"), u("HLC2", 7),
                ("DATA", struct.pack("<H", 0))]))

    long_path = "p" * 65000
    # What "aa archive -d dir" writes first: the directory, with no path.
    good("root-directory", directory("") + regular("f", b"data"))
    good("longest-record", record([u("TYP1", ord("D")), p("PATP", long_path),
                                   u("MOD2", 0o40755)]))
    good("many-small-records", b"".join(
        directory("d%05d" % i) for i in range(3000)))

    ok = regular("f", b"data") + directory("d")

    def raw(name, data):
        m.add("invalid-" + name, "aar", data, None)

    raw("bad-magic", b"AA02" + ok[4:])
    raw("bad-magic-later", ok + b"AA0" + b"2" + ok[4:])
    raw("length-zero", b"AA01\0\0")
    raw("length-five", b"AA01\5\0")
    raw("garbage", bytes(range(40)))
    raw("record-cut", ok[:len(ok) - 5])
    raw("prefix-cut", ok + b"AA0")
    raw("data-cut", ok[:len(regular("f", b"data")) - 1])
    raw("field-cut", record([u("TYP1", ord("D")), p("PATP", "d")])[:-1] +
        b"")
    inner = b"AA01" + struct.pack("<H", 6 + 5) + b"TYP1D"
    raw("no-path", inner)
    raw("no-type", record([p("PATP", "x")]))
    raw("empty-path", record([u("TYP1", ord("F")), p("PATP", "")]))
    raw("duplicate-type", record([u("TYP1", ord("D")), u("TYP1", ord("F")),
                                  p("PATP", "x")]))
    raw("duplicate-cluster", record([u("TYP1", ord("F")), p("PATP", "x"),
                                     u("HLC2", 1), u("HLC4", 1)]))
    raw("duplicate-data", record([u("TYP1", ord("F")), p("PATP", "x"),
                                  ("DATA", b"\1\0"), ("DATB", b"\1\0\0\0")]))
    raw("unknown-type", record([u("TYP1", ord("D")), p("PATP", "x"),
                                ("ABCX", b"1234")]))
    raw("blob-cut", record([u("TYP1", ord("F")), p("PATP", "x"),
                            ("XATA", b"\2\0")]) + b"z")
    raw("blob-too-large",
        record([u("TYP1", ord("F")), p("PATP", "x"),
                ("XATC", struct.pack("<Q", 2**64 - 1)),
                ("ACLA", b"\1\0")]) + b"z")
    raw("string-cut", record([u("TYP1", ord("D")),
                              ("PATP", struct.pack("<H", 50) + b"short")]))
    raw("time-cut", record([u("TYP1", ord("D")), p("PATP", "x"),
                            ("MTMT", bytes(8))]))
    raw("uid-too-large", record([u("TYP1", ord("D")), p("PATP", "x"),
                                 u("UID8", 1 << 32)]))
    raw("mode-too-large", record([u("TYP1", ord("D")), p("PATP", "x"),
                                  u("MOD8", 1 << 40)]))
    raw("failed-record-in-the-middle", directory("a") + b"AA01\3\0" +
        directory("b"))
    m.close()
