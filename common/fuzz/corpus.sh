#!/usr/bin/env bash
#
# corpus.sh <obj> <common> <target>...: writes the start corpus of the fuzz
# targets to <obj>/corpus/<target>/. The files come from the test fixtures
# (tests/scripts/gen-fixtures.py) and the test PKI (tests/scripts/mkpki.sh,
# needs the openssl tool; without it the crypto targets get only the small
# files below). The DER, CMS and requirement blobs of signed Mach-O files are
# written by "make corpus" in codesign/fuzz, into obj/corpus/for-common/; the
# project files, property lists, schemes and workspaces of xc-project-build by
# "make corpus" in xc-project-build/fuzz.
# Called by "make corpus".

set -eu

obj=$1
root=$2
shift 2
targets=("$@")
python=${PYTHON:-python3}
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work" "$out"
mkdir -p "$work" "$out"

for target in "${targets[@]}"; do
  mkdir -p "$out/$target"
done

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

"$python" -I - "$work/data" "$out" "$root/tests/scripts" "${targets[@]}" \
  <<'PYTHON'
import os
import struct
import sys

data, out = sys.argv[1], sys.argv[2]
sys.path.insert(0, sys.argv[3])
targets = sys.argv[4:]


def cases(directory, limit):
    """(name, format, input) of the cases, the small ones first."""
    base = os.path.join(data, directory)
    result = []
    for line in open(os.path.join(base, "manifest.txt")):
        name, fmt, _ = line.rstrip("\n").split("\t")
        raw = open(os.path.join(base, name + ".in"), "rb").read()
        if len(raw) <= limit:
            result.append((name, fmt, raw))
    return result


for target in ("xz", "adc", "lzvn", "lzbitmap"):
    if target in targets:
        for name, fmt, raw in cases(target, 20000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

for target in ("xar", "pbzx", "udif"):
    if target in targets:
        for name, fmt, raw in cases(target, 400000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

# The cases of the tests of other readers that take the same input: XAR
# members in every encoding, odd tables and the metadata of signatures; pbz
# streams of the other compressions; AEA files with LZFSE; disks with an HFS
# volume.
for directory, target in (("xardata", "xar"), ("xarodd", "xar"),
                          ("xarmeta", "xar"), ("pbzkinds", "pbzx"),
                          ("aealzfse", "aea"), ("hfsdisk", "udif")):
    if target in targets:
        for name, fmt, raw in cases(directory, 400000):
            with open(os.path.join(out, target, directory + "-" + name),
                      "wb") as f:
                f.write(raw)

if "gzip" in targets:
    # The first byte is the size of the pieces.
    for name, fmt, raw in cases("inflate", 3000):
        if fmt == "gzip":
            with open(os.path.join(out, "gzip", name), "wb") as f:
                f.write(b"\x20" + raw)
    # Recipes for valid streams (see fuzz-gzip.cpp): 0, level, blocks,
    # flags, data. Small blocks give many members, odd flags a tail of
    # junk.
    text = b"The quick brown fox jumps over the lazy dog. " * 40
    for level in (1, 6, 12):
        for blocks, flags in ((255, 0), (0, 0), (1, 1), (0, 6)):
            name = "recipe-l%d-b%d-f%d" % (level, blocks, flags)
            with open(os.path.join(out, "gzip", name), "wb") as f:
                f.write(b"\x20\x00" + bytes([level, blocks, flags]) + text)

if "streams" in targets:
    # The first byte selects the decoder (0 zlib, 1 bzip2, 2 xz, 3 .lzma) and
    # the size of the pieces. The streams come from Python's encoders and
    # from the xz and zlib cases of the tests.
    import bz2
    import lzma
    import zlib

    def stream(name, codec, raw, pieces_list=(0, 7)):
        for pieces in pieces_list:
            with open(os.path.join(out, "streams", "%s-%d" % (name, pieces)),
                      "wb") as f:
                f.write(bytes([codec | pieces << 2]) + raw)

    text = b"The quick brown fox jumps over the lazy dog. " * 60
    for level in (1, 9):
        stream("zlib-%d" % level, 0, zlib.compress(text, level))
        stream("bzip2-%d" % level, 1, bz2.compress(text, level))
        stream("xz-%d" % level, 2, lzma.compress(text, preset=level))
        stream("lzma-%d" % level, 3,
               lzma.compress(text, format=lzma.FORMAT_ALONE, preset=level))
    stream("bzip2-two", 1, bz2.compress(b"a" * 100) + bz2.compress(text))
    stream("bzip2-junk", 1, bz2.compress(text) + b"junk")
    stream("xz-padded", 2, lzma.compress(b"") + bytes(4) + lzma.compress(text))
    stream("xz-sha256", 2, lzma.compress(text, check=lzma.CHECK_SHA256))
    stream("zlib-empty", 0, zlib.compress(b""))
    for name, fmt, raw in cases("inflate", 3000):
        if fmt == "zlib":
            stream(name, 0, raw, (7,))
    for name, fmt, raw in cases("xz", 3000):
        stream(name, 2, raw, (7,))

if "hfsplus" in targets:
    # The small volumes (the HFSX one and the one without permissions).
    for name, fmt, raw in cases("hfsplus", 300000):
        with open(os.path.join(out, "hfsplus", name), "wb") as f:
            f.write(raw)
    # The volume of the tests is too large; a small one with a file of each
    # kind of HFS compression (decmpfs types 3, 4, 7, 8, 11, 12 and 9), the
    # files in the resource fork with two blocks.
    from fixtures import common, hfsplus
    b = hfsplus.Builder()
    for kind in hfsplus.ATTR_KINDS + hfsplus.RSRC_KINDS:
        if kind in hfsplus.RSRC_KINDS:
            content = common.text_bytes(kind, 70000)
        elif kind.endswith("-stored"):
            content = common.random_bytes(kind, 300)
        else:
            content = common.text_bytes(kind, 3000)
        b.add(kind, "file", content=content, compress=kind)
    b.add("link", "symlink", target="attr")
    with open(os.path.join(out, "hfsplus", "compressed"), "wb") as f:
        f.write(b.build())

if "cpio" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in (cases("cpio", 20000) +
                           [("links-" + n, f, r)
                            for n, f, r in cases("cpiolinks", 20000)]):
        for first in (1, 0x81, 0x10):
            with open(os.path.join(out, "cpio", "%s-%d" % (name, first)),
                      "wb") as f:
                f.write(bytes([first]) + raw)

for target in ("aea", "xml"):
    if target in targets:
        for name, fmt, raw in cases(target,
                                    400000 if target == "aea" else 100000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

if "xmlwrite" in targets:
    for name, fmt, raw in cases("xml", 20000):
        with open(os.path.join(out, "xmlwrite", name), "wb") as f:
            f.write(raw)

if "zip" in targets:
    # Archives with stored and deflated entries, links, Zip64 and data
    # descriptors.
    import io
    import zipfile

    def entry(name, mode, method=zipfile.ZIP_STORED):
        info = zipfile.ZipInfo(name, (2001, 2, 3, 4, 5, 6))
        info.create_system = 3
        info.external_attr = mode << 16
        info.compress_type = method
        return info

    class Stream(io.RawIOBase):
        def __init__(self):
            self.data = b""

        def writable(self):
            return True

        def write(self, b):
            self.data += bytes(b)
            return len(b)

    for name, streamed, zip64 in (("plain", False, False),
                                  ("zip64", False, True),
                                  ("descriptor", True, False),
                                  ("descriptor64", True, True)):
        target = Stream() if streamed else io.BytesIO()
        with zipfile.ZipFile(target, "w") as z:
            z.writestr(entry("d/", 0o40755), "")
            for method, leaf in ((zipfile.ZIP_STORED, "stored"),
                                 (zipfile.ZIP_DEFLATED, "deflated")):
                with z.open(entry("d/" + leaf, 0o100644, method), "w",
                            force_zip64=zip64) as f:
                    f.write(b"abc" * 100)
            z.writestr(entry("l", 0o120777), "d/stored")
        with open(os.path.join(out, "zip", name), "wb") as f:
            f.write(target.data if streamed else target.getvalue())

if "plist" in targets:
    # The property lists of the tests that the sizes allow.
    cases_dir = os.path.join(data, "plist", "cases")
    for name in sorted(os.listdir(cases_dir)):
        if not name.endswith(".plist"):
            continue
        raw = open(os.path.join(cases_dir, name), "rb").read()
        if len(raw) <= 20000:
            with open(os.path.join(out, "plist", name), "wb") as f:
                f.write(raw)

if "macho" in targets:
    # The synthetic Mach-O files of the tests (no signatures: see the
    # note at the start of the file).
    macho_dir = os.path.join(data, "macho")
    for name in sorted(os.listdir(macho_dir)):
        path = os.path.join(macho_dir, name)
        if name != "manifest.txt" and os.path.isfile(path):
            with open(os.path.join(out, "macho", name), "wb") as f:
                f.write(open(path, "rb").read())

if "ar" in targets:
    def member(name, content):
        head = "%-16s%-12d%-6d%-6d%-8s%-10d`\n" % (name, 0, 0, 0, "100644",
                                                   len(content))
        return head.encode() + content + b"\n" * (len(content) & 1)

    seeds = {
        "bsd": member("__.SYMDEF", b"table") + member("a.o", b"odd") +
               member("#1/8", b"long.o\0\0code"),
        "gnu": member("/", b"table") + member("//", b"long_name.o/\nb.o/\n") +
               member("a.o/", b"x") + member("/0", b"yz") + member("/13", b""),
    }
    for name, raw in seeds.items():
        with open(os.path.join(out, "ar", name), "wb") as f:
            f.write(b"!<arch>\n" + raw)

if "aar" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in cases("aar", 20000):
        for first in (1, 0x81, 0x10):
            with open(os.path.join(out, "aar", "%s-%d" % (name, first)),
                      "wb") as f:
                f.write(bytes([first]) + raw)

if "car" in targets:
    # The catalogs that the target makes itself, without and with a change (see
    # fuzz-car.cpp).
    for profile in range(3):
        for name, change in (("plain", b""), ("changed", b"\0\2\0\0\1")):
            with open(os.path.join(out, "car", "%s-%d" % (name, profile)),
                      "wb") as f:
                f.write(bytes([profile]) + change)

if "catalog" in targets:
    # The first byte is the type of the set: color, image, app icon, data.
    seeds = {
        0: b'{"colors":[{"idiom":"universal","color":{"color-space":"srgb",'
           b'"components":{"red":"1","green":"0.5","blue":"0xFF",'
           b'"alpha":1}}}],"info":{"author":"xcode","version":1}}',
        1: b'{"images":[{"idiom":"universal","scale":"2x","filename":"a.png",'
           b'"appearances":[{"appearance":"luminosity","value":"dark"}],'
           b'"resizing":{"mode":"9-part","center":{"mode":"tile","width":1},'
           b'"cap-insets":{"top":1}}}],"properties":'
           b'{"template-rendering-intent":"template"}}',
        2: b'{"images":[{"idiom":"mac","size":"16x16","scale":"1x"}]}',
        3: b'{"data":[{"idiom":"universal","filename":"x",'
           b'"universal-type-identifier":"public.data"}]}',
    }
    for kind, raw in seeds.items():
        with open(os.path.join(out, "catalog", "set-%d" % kind), "wb") as f:
            f.write(bytes([kind]) + raw)

if "png" in targets:
    for name, fmt, raw in cases("png", 20000):
        with open(os.path.join(out, "png", name), "wb") as f:
            f.write(b"\x01" + raw)

if "icc" in targets:
    # The profiles of the PNG files of the color tests.
    for name, fmt, raw in cases("colorprofile", 100000):
        at = raw.find(b"iCCP")
        if at >= 0:
            size = struct.unpack(">I", raw[at - 4:at])[0]
            body = raw[at + 4:at + 4 + size]
            with open(os.path.join(out, "icc", name), "wb") as f:
                f.write(zlib.decompress(body[body.index(0) + 2:]))

if "jpeg" in targets:
    for name, fmt, raw in cases("jpeg", 20000):
        with open(os.path.join(out, "jpeg", name), "wb") as f:
            f.write(raw)

if "nib" in targets:
    # An archive of UIKit with one object of a class with a fallback and a
    # value of each type, and the empty archive.
    def archive(objects, keys, values, classes, trailer):
        head, body, at = [1, 10], b"", 50
        for count, section in (objects, keys, values, classes):
            head += [count, at]
            body += section
            at += len(section)
        return b"NIBArchive" + struct.pack("<10I", *head) + body + trailer

    empty = (0, b"")
    values = (b"\x80\x00\x05" + b"\x80\x01\x00\x01" +
              b"\x80\x02\x00\x00\x01\x00" + b"\x80\x03" + b"\xff" * 8 +
              b"\x81\x04" + b"\x81\x05" + b"\x81\x06\x00\x00\x80\x3f" +
              b"\x81\x07" + bytes(6) + b"\xf0\xbf" + b"\x81\x08\x83abc" +
              b"\x81\x09" + b"\x81\x0a\x01\x00\x00\x00")
    classes = b"\x82\x81\x01\x00\x00\x00A\x00" + b"\x88\x80NSColor\x00"
    seeds = {
        "values": archive((2, b"\x80\x80\x8b\x81\x80\x80"), (2, b"\x81a\x81b"),
                          (11, values), (2, classes), b"LNE\x00"),
        "empty": archive(empty, empty, empty, empty, b""),
    }
    for name, seed in seeds.items():
        with open(os.path.join(out, "nib", name), "wb") as f:
            f.write(seed)

if "partitions" in targets:
    # The tables are in the first sectors of a disk of 4 MiB.
    for name, fmt, raw in cases("partitions", 1 << 30):
        with open(os.path.join(out, "partitions", name), "wb") as f:
            f.write(raw[:70000])

if "sparse" in targets:
    # One sector per band; the second seed has an index of two parts.
    def node(table, entries, fields):
        data = bytearray(4096)
        data[0:4] = b"sprs"
        for offset, fmt, value in fields:
            struct.pack_into(fmt, data, offset, value)
        for i, entry in enumerate(entries):
            struct.pack_into(">I", data, table + 4 * i, entry)
        return bytes(data)

    header = [(4, ">I", 3), (8, ">I", 1), (12, ">I", 1), (16, ">I", 8)]
    seeds = {
        "one": node(64, [3, 1], header) + b"a" * 1024,
        "chain": node(64, [2], header + [(20, ">Q", 4608)]) + b"b" * 512
        + node(56, [5], [(4, ">I", 1)]) + b"c" * 512,
    }
    for name, seed in seeds.items():
        with open(os.path.join(out, "sparse", name), "wb") as f:
            f.write(seed)

if "apfs" in targets:
    # Changes of a container that fuzz-apfs.cpp makes: none, and one in each
    # block that has a structure, and in the values of the leaves.
    for flags in range(8):
        with open(os.path.join(out, "apfs", "whole-%d" % flags), "wb") as f:
            f.write(bytes([flags]))
        for block in [*range(1, 40), 85, 86]:
            for offset in (0, 8, 32, 40, 56, 128, 3700, 3900, 4000, 4056):
                name = "change-%d-%d-%d" % (flags, block, offset)
                with open(os.path.join(out, "apfs", name), "wb") as f:
                    f.write(bytes([flags, block, offset & 255, offset >> 8, 0,
                                   1]))


def crc16(header):
    crc = 0
    for byte in header[:124]:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xffff
    return crc


def macbinary(data, resource=b"", version=130, name=b"Xcode.dmg"):
    """A MacBinary II or III file: the header, then each fork padded to a
    multiple of 128 bytes."""
    header = bytearray(128)
    header[1] = len(name)
    header[2:2 + len(name)] = name
    header[65:69] = b"devi"
    header[69:73] = b"ddsk"
    header[83:87] = struct.pack(">I", len(data))
    header[87:91] = struct.pack(">I", len(resource))
    header[91:99] = struct.pack(">II", 3000000000, 3000000001)
    header[102:106] = b"mBIN" if version == 130 else b"\0\0\0\0"
    header[122] = version
    header[123] = 129
    header[124:126] = struct.pack(">H", crc16(header))
    pad = lambda part: part + bytes(-len(part) % 128)
    return bytes(header) + pad(data) + pad(resource)


# The files that the target "known" starts from: a disk image, a XAR archive
# and text, as they are and in a MacBinary file, each with the modes that
# select the hash, the decoys and the verdict.
pieces = {}
for case_dir in ("udif", "xar"):
    for name, fmt, raw in cases(case_dir, 3000):
        pieces[case_dir + "-" + name] = raw
        break
pieces["text"] = b"Xcode 4.3.3 for Lion\n" * 3
pieces["empty"] = b""

for name, raw in sorted(pieces.items()):
    wrapped = {
        "plain": raw,
        "macbinary": macbinary(raw),
        "macbinary-ii": macbinary(raw, b"resource fork", 129),
        "macbinary-cut": macbinary(raw)[:128 + len(raw)],
    }
    for kind, content in wrapped.items():
        if "macbinary" in targets and kind != "plain":
            with open(os.path.join(out, "macbinary", name + "-" + kind),
                      "wb") as f:
                f.write(content)
        if "known" in targets:
            for mode in (0, 1, 3, 8, 15, 16 + 6):
                with open(os.path.join(out, "known",
                                       "%s-%s-%d" % (name, kind, mode)),
                          "wb") as f:
                    f.write(bytes([mode]) + content)

if "macbinary" in targets:
    # A header without a data fork, with the checksum wrong, and a fork
    # that is longer than the file.
    good = macbinary(b"data")
    broken = bytearray(good)
    broken[124] ^= 1
    long_fork = bytearray(good)
    long_fork[83:87] = struct.pack(">I", 1 << 20)
    long_fork[124:126] = struct.pack(">H", crc16(long_fork))
    for name, content in (("empty-fork", macbinary(b"")),
                          ("bad-crc", bytes(broken)),
                          ("long-fork", bytes(long_fork))):
        with open(os.path.join(out, "macbinary", name), "wb") as f:
            f.write(content)

# CodeResources lists (resources.cpp, through the target "plist").
if "zip" in targets:
    # Archives with stored and deflated entries, links, Zip64 and data
    # descriptors.
    import io
    import zipfile

    def entry(name, mode, method=zipfile.ZIP_STORED):
        info = zipfile.ZipInfo(name, (2001, 2, 3, 4, 5, 6))
        info.create_system = 3
        info.external_attr = mode << 16
        info.compress_type = method
        return info

    class Stream(io.RawIOBase):
        def __init__(self):
            self.data = b""

        def writable(self):
            return True

        def write(self, b):
            self.data += bytes(b)
            return len(b)

    for name, streamed, zip64 in (("plain", False, False),
                                  ("zip64", False, True),
                                  ("descriptor", True, False),
                                  ("descriptor64", True, True)):
        target = Stream() if streamed else io.BytesIO()
        with zipfile.ZipFile(target, "w") as z:
            z.writestr(entry("d/", 0o40755), "")
            for method, leaf in ((zipfile.ZIP_STORED, "stored"),
                                 (zipfile.ZIP_DEFLATED, "deflated")):
                with z.open(entry("d/" + leaf, 0o100644, method), "w",
                            force_zip64=zip64) as f:
                    f.write(b"abc" * 100)
            z.writestr(entry("l", 0o120777), "d/stored")
        with open(os.path.join(out, "zip", name), "wb") as f:
            f.write(target.data if streamed else target.getvalue())

if "plist" in targets:
    sha1 = "AAECAwQFBgcICQoLDA0ODxAREhM="
    sha256 = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8="
    head = ('<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0">'
            "<dict>")
    rules = ("<key>rules2</key><dict><key>^Resources/</key><true/>"
             "<key>^.*</key><dict><key>weight</key><real>10</real></dict>"
             "</dict>")
    cases_text = {
        "resources-files2": "<key>files2</key><dict>"
        "<key>SDKs/a</key><data>%s</data>"
        "<key>SDKs/b</key><dict><key>hash2</key><data>%s</data>"
        "<key>hash</key><data>%s</data><key>optional</key><true/></dict>"
        "<key>SDKs/c</key><dict><key>symlink</key><string>../A&amp;B"
        "</string></dict>"
        "<key>Frameworks/F.framework</key><dict><key>cdhash</key>"
        "<data>%s</data><key>requirement</key><string>anchor apple"
        "</string></dict></dict>" % (sha1, sha256, sha1, sha1),
        "resources-legacy": "<key>files</key><dict><key>a</key>"
        "<data>%s</data></dict><key>files2</key><dict><key>a</key>"
        "<dict><key>hash2</key><data>%s</data></dict></dict>" % (sha1,
                                                                 sha256),
        "resources-duplicate": "<key>files2</key><dict><key>a</key>"
        "<data>%s</data><key>a</key><data>%s</data></dict>" % (sha1, sha1),
        "resources-bad-path": "<key>files2</key><dict><key>a/../b</key>"
        "<data>%s</data></dict>" % sha1,
        "resources-ambiguous": "<key>files2</key><dict><key>a</key><dict>"
        "<key>hash2</key><data>%s</data><key>symlink</key><string>x"
        "</string></dict></dict>" % sha256,
        "resources-empty": "<key>files2</key><dict/>",
        "resources-short-digest": "<key>files2</key><dict><key>a</key>"
        "<data>AAEC</data></dict>",
    }
    for name, body in cases_text.items():
        with open(os.path.join(out, "plist", name + ".plist"), "w") as f:
            f.write(head + body + rules + "</dict></plist>\n")

# A ticket, the XAR cases with the records of a ticket behind them, and disk
# images with a signature that holds one (see fuzz-ticket.cpp).
if "ticket" in targets:
    ticket = (b"s8ch" + struct.pack("<III", 1, 0, 24) + b"g8tk" +
              struct.pack("<HHIIQ", 2, 20, 1, 0, 1700000000) + b"\x02" +
              bytes(20))
    records = (b"t8lr" + struct.pack("<HHII", 1, 1, 0, 0) + ticket +
               b"t8lr" + struct.pack("<HHII", 1, 2, len(ticket), 0))
    wrapper = struct.pack(">II", 0xfade0b01, 8 + len(ticket)) + ticket
    superblob = struct.pack(">IIIII", 0xfade0cc0, 20 + len(wrapper), 1,
                            0x10002, 20) + wrapper
    koly = bytearray(512)
    koly[0:12] = struct.pack(">4sII", b"koly", 4, 512)
    koly[296:312] = struct.pack(">QQ", 16, len(superblob))
    seeds = {"ticket": b"\x00" + ticket,
             "image": b"\x02" + bytes(16) + superblob + bytes(koly)}
    for name, fmt, raw in cases("xar", 100000):
        seeds["package-" + name] = b"\x01" + raw + records
    for name, content in seeds.items():
        with open(os.path.join(out, "ticket", name), "wb") as f:
            f.write(content)
PYTHON

# A complete ticket for the target "ticket", signed by a made-up authority with
# the marker extensions of Apple's.
makeSignedTicket() {
  local name curve
  openssl ecparam -name secp384r1 -genkey -noout -out root.key &&
    openssl req -x509 -new -key root.key -days 3650 -subj "/CN=Fuzz Root" \
      -out root.pem || return 1
  printf '%s\n' 'basicConstraints=critical,CA:TRUE' \
    'keyUsage=critical,keyCertSign' '1.2.840.113635.100.6.2.17=ASN1:NULL' \
    > ca.ext
  printf '%s\n' 'keyUsage=critical,digitalSignature' \
    '1.2.840.113635.100.6.1.30=ASN1:NULL' > signer.ext

  for name in ca:root signer:ca; do
    curve=prime256v1
    openssl ecparam -name "$curve" -genkey -noout -out "${name%:*}.key" &&
      openssl req -new -key "${name%:*}.key" -subj "/CN=Fuzz ${name%:*}" \
        -out "${name%:*}.csr" &&
      openssl x509 -req -in "${name%:*}.csr" -CA "${name#*:}.pem" \
        -CAkey "${name#*:}.key" -set_serial 2 -days 3650 \
        -extfile "${name%:*}.ext" -out "${name%:*}.pem" &&
      openssl x509 -in "${name%:*}.pem" -outform der \
        -out "${name%:*}.der" || return 1
  done

  "$python" -I - <<'PYTHON' &&
import struct
import time

def sequence(content):
    size = len(content).to_bytes(2, "big")
    return b"\x30\x82" + size + content

with open("signer.der", "rb") as signer, open("ca.der", "rb") as ca:
    chain = sequence(signer.read() + ca.read())

payload = (b"g8tk" + struct.pack("<HHIIQ", 2, 20, 1, 0, int(time.time())) +
           b"\x02" + bytes(20))

with open("ticket", "wb") as f:
    f.write(b"s8ch" + struct.pack("<III", 1, len(chain), len(payload)) + chain +
            payload)
PYTHON
    openssl dgst -sha256 -sign signer.key -out signature ticket &&
    { printf '\0'; cat ticket signature; } > "$out/ticket/signed"
}

if [[ " ${targets[*]} " == *" ticket "* ]] && command -v openssl > /dev/null
then
  mkdir -p "$work/ticket"
  (cd "$work/ticket" && makeSignedTicket > /dev/null 2>&1) ||
    echo "the ticket corpus has no signed ticket" 1>&2
fi

if "$root/tests/scripts/mkpki.sh" "$work/pki" > /dev/null 2>&1; then
  for pem in "$work"/pki/*.pem; do
    cp "$pem" "$out/x509/$(basename "$pem")"
  done

  for key in "$work"/pki/*.key; do
    cp "$key" "$out/x509/$(basename "$key").pem"
    openssl pkey -in "$key" -outform der \
      > "$out/x509/$(basename "$key").der" 2> /dev/null || true
  done

  for crt in "$work"/pki/development.pem "$work"/pki/developer-id.pem \
             "$work"/pki/development-ec.pem; do
    [ -f "$crt" ] || continue
    openssl x509 -in "$crt" -outform der \
      > "$out/x509/$(basename "$crt" .pem).der"
    cp "$out/x509/$(basename "$crt" .pem).der" "$out/der/"
  done

  for p12 in "$work"/pki/*.p12; do
    cp "$p12" "$out/pkcs12/$(basename "$p12")"
    cp "$p12" "$out/x509/$(basename "$p12")"
  done

  # PKCS#12 files with other schemes and an empty password.
  for kind in development developer-id; do
    [ -f "$work/pki/$kind-identity.pem" ] || continue
    openssl pkcs12 -export -in "$work/pki/$kind.pem" \
      -inkey "$work/pki/$kind.key" -passout pass: \
      -out "$out/pkcs12/$kind-empty.p12" > /dev/null 2>&1 || true
    openssl pkcs12 -export -in "$work/pki/$kind.pem" \
      -inkey "$work/pki/$kind.key" -passout pass:fuzz -legacy \
      -out "$out/pkcs12/$kind-legacy.p12" > /dev/null 2>&1 || true
    openssl pkcs12 -export -in "$work/pki/$kind.pem" \
      -inkey "$work/pki/$kind.key" -passout pass: -nomac -keypbe AES-256-CBC \
      -out "$out/pkcs12/$kind-nomac.p12" > /dev/null 2>&1 || true
  done

  # The Xcode.app signatures of the disk images of Xcode 4.3 to 7.3.1.
  "$python" -I "$root/fuzz/xcode-seeds.py" "$work/pki" "$out/xcode" \
    "$(command -v openssl)" > /dev/null 2>&1 || true

  # XAR archives signed by a made-up PKI; the xar target takes their
  # certificates as the anchors.
  if [ -d "$out/xar" ]; then
    "$python" -I "$root/fuzz/signed-xar.py" "$out/xar" "$work/signed-xar" ||
      echo "signed-xar.py failed: the xar corpus has no signed archives" 1>&2
  fi

  printf 'fuzz' > "$work/content"
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -certfile "$work/pki/chain.pem" -outform der -nodetach \
    > "$out/cms/openssl-attached.der" 2> /dev/null || true
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -outform der > "$out/cms/openssl-detached.der" 2> /dev/null || true
fi

# Signed AEA files of profile 0 with a chain of their own (the target "aea"
# takes the trust anchor from the file).
if openssl=$(command -v openssl) && mkdir -p "$work/aea"; then
  (cd "$work/aea" && "$python" -I "$root/tests/scripts/signed-aea.py" \
     "$openssl" > /dev/null 2>&1) || true
  for aea in "$work"/aea/*.aea; do
    [ -f "$aea" ] && cp "$aea" "$out/aea/signed-$(basename "$aea")"
  done
fi

# Installer packages, unsigned and signed with the test PKI (pkg-seeds.sh), for
# the targets that read them.
if [[ " ${targets[*]} " == *" pkg "* || " ${targets[*]} " == *" xar "* ||
      " ${targets[*]} " == *" xarsign "* ]]; then
  "$root/fuzz/pkg-seeds.sh" "$work/pkgs" "$work/pkgs-src" > /dev/null 2>&1 ||
    true
  for pkg in "$work"/pkgs/*.pkg; do
    [ -f "$pkg" ] || continue
    for target in pkg xar; do
      [ -d "$out/$target" ] && cp "$pkg" "$out/$target/"
    done
  done
fi

# The packages as they are and as the parts that the target "xarsign" takes
# (see fuzz-xarsign.cpp); their tables as seeds of "xmlwrite".
if [ -d "$out/xarsign" ]; then
  "$python" -I - "$out" "$work/pkgs" <<'PYTHON'
import glob
import os
import struct
import sys
import zlib

out, pkgs = sys.argv[1], sys.argv[2]

for path in sorted(glob.glob(os.path.join(pkgs, "*.pkg"))):
    name = os.path.basename(path)[:-4]
    raw = open(path, "rb").read()
    size, _, stored = struct.unpack(">HHQ", raw[4:16])
    toc = zlib.decompress(raw[size:size + stored])
    heap = raw[size + stored:]
    seeds = {"xarsign/" + name: b"\0" + raw,
             "xarsign/stamped-" + name: b"\2" + raw}
    if len(toc) < 65536:
        seeds["xarsign/parts-" + name] = (b"\1" +
                                          struct.pack(">H", len(toc)) + toc +
                                          heap)
    if os.path.isdir(os.path.join(out, "xmlwrite")):
        seeds["xmlwrite/" + name] = toc
    for target, content in seeds.items():
        with open(os.path.join(out, target), "wb") as f:
            f.write(content)
PYTHON
fi

# The crypto target (see fuzz-crypto.cpp): RSA and ECDSA signatures that
# verify, made with the openssl tool, and inputs of the ciphers and hashes,
# which need none.
if [ -d "$out/crypto" ]; then
  "$python" -I - "$work/crypto" "$out/crypto" <<'PYTHON'
import hashlib
import os
import subprocess
import sys

work, out = sys.argv[1], sys.argv[2]
os.makedirs(work, exist_ok=True)


def seed(name, data):
    with open(os.path.join(out, name), "wb") as f:
        f.write(data)


def openssl(*args):
    return subprocess.run(("openssl",) + args, check=True,
                          stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL).stdout


def integer(der):
    """The value of a DER INTEGER at the start of 'der', and the rest."""
    size = der[1]
    return der[2:2 + size].lstrip(b"\0"), der[2 + size:]


message = os.path.join(work, "message")
with open(message, "wb") as f:
    f.write(b"fuzz")

try:
    for algorithm, (selector, name) in enumerate(((0, "sha1"),
                                                  (1, "sha256"),
                                                  (2, "sha384"))):
        digest = hashlib.new(name, b"fuzz").digest()
        for bits in (1024, 2048):
            key = os.path.join(work, "rsa%d.key" % bits)
            if not os.path.exists(key):
                openssl("genpkey", "-algorithm", "RSA", "-pkeyopt",
                        "rsa_keygen_bits:%d" % bits, "-out", key)
            modulus = bytes.fromhex(openssl(
                "rsa", "-in", key, "-noout", "-modulus").decode()
                .strip().split("=")[1])
            signature = openssl("dgst", "-" + name, "-sign", key, message)
            seed("rsa%d-%s" % (bits, name),
                 bytes([0, selector]) + len(modulus).to_bytes(2, "big") +
                 modulus + b"\3\1\0\1" + digest + signature)
        key = os.path.join(work, "ec.key")
        if not os.path.exists(key):
            openssl("genpkey", "-algorithm", "EC", "-pkeyopt",
                    "ec_paramgen_curve:P-256", "-out", key)
        point = openssl("pkey", "-in", key, "-pubout", "-outform",
                        "DER")[-64:]
        der = openssl("dgst", "-" + name, "-sign", key, message)
        r, rest = integer(der[2:])
        s, _ = integer(rest)
        seed("ecdsa-" + name, bytes([1, selector]) + point + digest +
             r.rjust(32, b"\0") + s.rjust(32, b"\0"))
except (OSError, subprocess.CalledProcessError):
    print("openssl failed: no RSA and ECDSA seeds", file=sys.stderr)

# CBC: AES with each key size, 3DES, RC2 with a 5-byte key.
for name, selector, key, block in (("aes128", 0, 16, 16),
                                   ("aes256", 3, 32, 16),
                                   ("3des", 1, 24, 8),
                                   ("rc2", 2, 5, 8)):
    seed("cbc-" + name, bytes([2, selector, key]) + bytes(range(key)) +
         bytes(block) + hashlib.sha256(name.encode()).digest() * 3)
seed("hash-empty", bytes([3, 0]))
seed("hash-blocks", bytes([3, 63]) + bytes(range(256)) * 3)
PYTHON
fi

# Small files for the targets that need no tool: a time-stamp response (a
# status without a token), URLs, requirements and patterns of the rules of
# CodeResources, each with a text to search.
printf '\x30\x05\x30\x03\x02\x01\x02' > "$out/cms/tsresp-rejected"
printf '%s\n' 'http://timestamp.example.com/ts' 'http://[::1]:8080/a?b#c' \
  'HTTP://host:80' > "$out/http/urls"
printf 'HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Type: a/b\r\nContent-Length: 5\r\n\r\nhello' \
  > "$out/http/length"
printf 'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b\r\nhello\r\n0\r\nA: b\r\n\r\n' \
  > "$out/http/chunks"
printf '%s' 'designated => identifier "a" and anchor apple generic and certificate leaf[subject.OU] = "TEAM123456"' \
  > "$out/requirements/designated.txt"
printf '%s' 'identifier "com.example" and info[CFBundleVersion] >= "2" or entitlement["a"] exists and !(anchor apple)' \
  > "$out/requirements/expression.txt"
printf '%s\n' 'host => anchor apple' 'library => cdhash H"0000000000000000000000000000000000000000"' \
  > "$out/requirements/set.txt"
printf '%s\n' '// !$*UTF8*$!' '{ a = b; c = (d, "e f"); g = { h = 1; }; }' \
  > "$out/openstep/project"
printf '%s\n' '{ "a b" = <00ff>; c = ( 1, 2, ); /* x */ d = "\\U00e9\\n"; }' \
  > "$out/openstep/escapes"
printf '%s\n' '(a, b = c)' > "$out/openstep/invalid"
printf '%s\n' '^(Frameworks|PlugIns)/.+\.(png|jpg)$' 'PlugIns/a/b.png' \
  > "$out/regex/default"
printf '%s\n' '^[0-9a-f]{40}$' '0123456789abcdef0123456789abcdef01234567' \
  > "$out/regex/interval"
printf '%s\n' '^(a*)*(a|aa)+[[:alpha:][.hyphen.]]x{0,2}$' 'aaaaaaaaaaaaaaaaaaaaaaaaa' \
  > "$out/regex/nested"
printf '%s\n' '(^$|[[:<:]]b)?\{[^]a-c]' 'a b{x' > "$out/regex/assertions"

for target in "${targets[@]}"; do
  echo "  $target: $(ls "$out/$target" | wc -l) files"
done
