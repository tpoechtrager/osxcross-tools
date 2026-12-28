# Test data for the whole tool: made-up archives in every format that it
# reads, from one model of a few files. The expectations are computed from
# the model, not by reading what the tool wrote. See ../gen-fixtures.py for
# the files of a case.

import binascii
import bz2
import gzip
import hashlib
import lzma
import os
import struct
import time
import zlib

from . import aar, aea, apfs, common, hfsdisk, hfsplus, lzfse, pbzx, udif


class E:
    def __init__(self, path, kind, perm, data=b"", link="", uid=501, gid=20,
                 mtime=1700000000):
        self.path = path
        self.kind = kind
        self.perm = perm
        self.data = data
        self.link = link
        self.uid = uid
        self.gid = gid
        self.mtime = mtime


def tree():
    """The files of the model, a directory before what is in it."""
    return [
        E("d", "dir", 0o755),
        E("d/a.txt", "file", 0o644, common.text_bytes("a", 3000)),
        E("d/empty", "file", 0o600, b""),
        E("d/run", "file", 0o4755, b"\xcf\xfa\xed\xfe", uid=0, gid=0),
        E("d/lnk", "symlink", 0o777, link="a.txt"),
        E("d/tab\tname", "file", 0o644, b"control character"),
        E("d/back\\slash", "file", 0o644, b"backslash"),
        E("big.bin", "file", 0o644, common.random_bytes("big", 70000),
          mtime=1700000100),
    ]


def escape(text):
    out = []
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ord(ch) < 0x20 or ord(ch) == 0x7f:
            out.append("\\x%02x" % ord(ch))
        else:
            out.append(ch)
    return "".join(out)


def num(value):
    return "-" if value is None else str(value)


def row(path, kind, perm, uid, gid, mtime, size, link, digest=None):
    """A line of "ls" (digest is None) or "ls -s"."""
    fields = [escape(path), kind,
              "-" if perm is None else "%o" % perm, num(uid), num(gid),
              num(mtime), num(size), escape(link) if link else "-"]
    if digest is not None:
        fields.append(digest or "-")
    return "\t".join(fields) + "\n"


def sha1(data):
    return hashlib.sha1(data).hexdigest()


def generic_listing(entries, prefix="", times=True, hardlinks=None):
    """The "ls" and "ls -s" expectations of entries as a format with all
    metadata lists them. 'hardlinks' maps a path to (kind, link, size)."""
    plain = lss = ""
    for e in entries:
        kind, link = e.kind, e.link
        size = len(e.data) if e.kind == "file" else None
        if hardlinks and e.path in hardlinks:
            kind, link, size = hardlinks[e.path]
        typ = {"dir": "dir", "file": "file", "symlink": "symlink"}.get(
            kind, kind)
        args = (prefix + e.path, typ, e.perm, e.uid, e.gid,
                e.mtime if times else None, size, link)
        plain += row(*args)
        digest = sha1(e.data) if e.kind == "file" and typ == "file" else ""
        lss += row(*(args + (digest,)))
    return plain, lss


def cat_lines(entries, prefix=""):
    """The paths are escaped as in the listing, so that a tab stays in the
    field."""
    lines = []
    for e in entries:
        if e.kind == "dir":
            lines.append("%s\tdir" % escape(prefix + e.path))
        elif e.kind == "symlink":
            lines.append("%s\tsymlink\t%s" % (escape(prefix + e.path),
                                               e.link))
        else:
            lines.append("%s\tfile\t%d\t%s" % (
                escape(prefix + e.path), len(e.data),
                hashlib.sha256(e.data).hexdigest()))
    return "\n".join(lines) + "\n"


def typebits(e):
    return {"dir": 0o040000, "file": 0o100000, "symlink": 0o120000}[e.kind]


def counts(entries):
    files = [e for e in entries if e.kind == "file"]
    return ("%d files, %d directories, %d symbolic links, 0 other; %d bytes "
            "of file data" % (len(files),
                              len([e for e in entries if e.kind == "dir"]),
                              len([e for e in entries
                                   if e.kind == "symlink"]),
                              sum(len(e.data) for e in files)))


class Case:
    def __init__(self, directory, name):
        self.directory = directory
        self.name = name

    def put(self, suffix, data):
        if isinstance(data, list):
            data = "\n".join(data) + "\n"

        if isinstance(data, str):
            data = data.encode("utf-8")
        with open(os.path.join(self.directory, self.name + suffix),
                  "wb") as f:
            f.write(data)


def add(directory, name, data, ls=None, lss=None, cat=None, raw=None,
        info=None):
    case = Case(directory, name)
    case.put(".in", data)
    for suffix, value in ((".ls", ls), (".lss", lss), (".cat", cat),
                          (".raw", raw), (".info", info)):
        if value is not None:
            case.put(suffix, value)


# cpio

def newc(entries, trailer=True, crc=False):
    out = bytearray()
    items = list(entries)
    if trailer:
        items.append(dict(name="TRAILER!!!", mode=0, data=b""))
    for e in items:
        name = e["name"].encode("utf-8") + b"\0"
        data = e["data"]
        check = sum(data) & 0xffffffff if crc else 0
        fields = (e.get("ino", 0), e["mode"], e.get("uid", 0),
                  e.get("gid", 0), e.get("nlink", 1), e.get("mtime", 0),
                  len(data), 0, e.get("dev", 0), 0, 0, len(name), check)
        out += (b"070702" if crc else b"070701") + b"".join(b"%08x" % v for v in fields) + name
        out += bytes(-len(out) % 4) + data + bytes(-len(data) % 4)
    return bytes(out)


def cpio_entries(entries, prefix="./"):
    items = []
    for i, e in enumerate(entries):
        items.append(dict(name=prefix + e.path, mode=typebits(e) | e.perm,
                          data=e.link.encode() if e.kind == "symlink"
                          else e.data, uid=e.uid, gid=e.gid, mtime=e.mtime,
                          ino=i + 1, dev=7))
    return items


def cpio_odc(items):
    out = bytearray()
    for e in items + [dict(name="TRAILER!!!", mode=0, data=b"")]:
        name = e["name"].encode("utf-8") + b"\0"
        out += b"070707"
        for value, width in ((e.get("dev", 0), 6), (e.get("ino", 0), 6),
                             (e["mode"], 6), (e.get("uid", 0), 6),
                             (e.get("gid", 0), 6), (e.get("nlink", 1), 6),
                             (0, 6), (e.get("mtime", 0), 11),
                             (len(name), 6), (len(e["data"]), 11)):
            out += ("%0*o" % (width, value)).encode("ascii")
        out += name + e["data"]
    return bytes(out)


def cpio_cases(directory):
    entries = tree()
    plain, lss = generic_listing(entries, "./")
    # symbolic links have no size column in the listing of cpio
    cat = cat_lines(entries, "")
    items = cpio_entries(entries)
    info = counts(entries)
    odc = cpio_odc(items)
    nc = newc(items)
    add(directory, "cpio-odc", odc, plain, lss, cat,
        info=["variant: odc", "entries: " + info])
    add(directory, "cpio-newc", nc, plain, lss, cat,
        info=["variant: newc", "entries: " + info])
    add(directory, "cpio-crc", newc(items, crc=True), plain, lss, cat,
        info=["variant: newc with checksums (crc)",
              "not checked: the checksums of the entries (crc variant)"])
    gz = gzip.compress(nc, 6, mtime=0)
    add(directory, "gzip-cpio", gz, plain, lss, cat, raw=nc,
        info=["variant: newc", "entries: " + info])
    xz = lzma.compress(nc)
    add(directory, "xz-cpio", xz, plain, lss, cat, raw=nc,
        info=["format: xz-compressed cpio archive", "variant: newc",
              "entries: " + info])
    bz = bz2.compress(nc)
    add(directory, "bzip2-cpio", bz, plain, lss, cat, raw=nc,
        info=["format: bzip2-compressed cpio archive", "variant: newc",
              "entries: " + info])
    add(directory, "xz-cpio-odc", lzma.compress(odc), plain, lss, cat, raw=odc,
        info=["variant: odc"])

    # Hard links: odc has the data with every link, newc with the last one.
    data = common.text_bytes("link", 500)
    link_entries = [E("one", "file", 0o644, data), E("two", "file", 0o644,
                                                     data)]
    hard = [dict(name="one", mode=0o100644, data=data, ino=9, dev=1,
                 nlink=2, uid=501, gid=20, mtime=1700000000),
            dict(name="two", mode=0o100644, data=data, ino=9, dev=1,
                 nlink=2, uid=501, gid=20, mtime=1700000000)]
    expected_cat = cat_lines(link_entries)
    link_row = {"two": ("hardlink", "one", len(data))}
    plain, lss = generic_listing(link_entries, hardlinks=link_row)
    # The data is with every link, so -s hashes it for both.
    lss = lss.replace("\tone\t-\n", "\tone\t%s\n" % sha1(data))
    add(directory, "cpio-odc-links", cpio_odc(hard), plain, lss, expected_cat)
    first = dict(hard[0], data=b"")
    nc_links = newc([first, hard[1]])
    # In the new format the first link has no data, but the listing shows the
    # size and the hash of the data that it gets from the last link.
    plain = row("one", "file", 0o644, 501, 20, 1700000000, len(data), "") + \
        row("two", "hardlink", 0o644, 501, 20, 1700000000, len(data), "one")
    lss = row("one", "file", 0o644, 501, 20, 1700000000, len(data), "",
              sha1(data)) + \
        row("two", "hardlink", 0o644, 501, 20, 1700000000, len(data), "one",
            sha1(data))
    add(directory, "cpio-newc-links", nc_links, plain, lss, expected_cat)
    add(directory, "gzip-cpio-links", gzip.compress(nc_links, 6, mtime=0),
        plain, lss, expected_cat)
    add(directory, "xz-cpio-links", lzma.compress(nc_links), plain, lss,
        expected_cat)
    add(directory, "bzip2-cpio-links", bz2.compress(nc_links), plain, lss,
        expected_cat)

    # The data is with the middle link of three.
    ents = [dict(name=n, mode=0o100644, data=b"", ino=9, dev=1, nlink=3,
                 uid=501, gid=20, mtime=1700000000)
            for n in ("one", "mid", "three")]
    ents[1]["data"] = data
    rows = [("one", "file", ""), ("mid", "hardlink", "one"),
            ("three", "hardlink", "one")]
    plain = "".join(row(n, k, 0o644, 501, 20, 1700000000, len(data), l)
                    for n, k, l in rows)
    lss = "".join(row(n, k, 0o644, 501, 20, 1700000000, len(data), l,
                      sha1(data)) for n, k, l in rows)
    add(directory, "cpio-newc-links3", newc(ents), plain, lss,
        cat_lines([E(n, "file", 0o644, data) for n, _, _ in rows]))

    # Several links with data and one without: it is not known which data
    # the empty one gets, so the sizes are those of the headers.
    amb = [dict(name="a", mode=0o100644, data=b"xx", ino=4, dev=1, nlink=3,
                uid=501, gid=20, mtime=1700000000),
           dict(name="b", mode=0o100644, data=b"yy", ino=4, dev=1, nlink=3,
                uid=501, gid=20, mtime=1700000000),
           dict(name="c", mode=0o100644, data=b"", ino=4, dev=1, nlink=3,
                uid=501, gid=20, mtime=1700000000)]
    plain = row("a", "file", 0o644, 501, 20, 1700000000, 2, "") + \
        row("b", "hardlink", 0o644, 501, 20, 1700000000, 2, "a") + \
        row("c", "hardlink", 0o644, 501, 20, 1700000000, 0, "a")
    lss = row("a", "file", 0o644, 501, 20, 1700000000, 2, "", sha1(b"xx")) + \
        row("b", "hardlink", 0o644, 501, 20, 1700000000, 2, "a",
            sha1(b"yy")) + \
        row("c", "hardlink", 0o644, 501, 20, 1700000000, 0, "a", sha1(b""))
    add(directory, "cpio-newc-links-ambiguous", newc(amb), plain, lss)

    # Damaged: cut off before the trailer.
    add(directory, "cpio-newc-cut", nc[:len(nc) // 2])


# Apple Archive

def aar_record(e, with_time=True):
    fields = [aar.u("TYP1", ord({"dir": "D", "file": "F",
                                 "symlink": "L"}[e.kind])),
              aar.p("PATP", e.path)]
    if e.kind == "symlink":
        fields.append(aar.p("LNKP", e.link))
    fields += [aar.u("UID2", e.uid), aar.u("GID2", e.gid),
               aar.u("MOD2", typebits(e) | e.perm)]
    if with_time:
        fields.append(("MTMT", struct.pack("<qI", e.mtime, 0)))
    if e.kind == "file":
        fields.append(aar.blob(len(e.data)))
    return aar.record(fields) + (e.data if e.kind == "file" else b"")


def aar_stream(entries, with_time=True):
    return b"".join(aar_record(e, with_time) for e in entries)


def aar_cases(directory):
    entries = tree()
    cat = cat_lines(entries)
    stream = aar_stream(entries)
    plain, lss = generic_listing(entries)
    info = ["entries: " + counts(entries)]
    add(directory, "aar", stream, plain, lss, cat, info=info)

    # An Apple Archive in an AEA file has no times, as the Xcode files.
    notime = aar_stream(entries, with_time=False)
    plain, lss = generic_listing(entries, times=False)
    blob = aea.build(notime, 4096, 4)
    add(directory, "aea", blob, plain, lss, cat, raw=notime,
        info=["profile: 0", "payload: %d bytes after decoding" % len(notime)])

    add(directory, "aea-zlib", aea.build(notime, 4096, 4, compression="zlib"),
        plain, lss, cat, raw=notime, info=["zlib, SHA-256"])

    for kind in ("4", "b"):
        unsupported = bytearray(aea.build(notime, 4096, 4, auth=0))
        unsupported[12 + 128 + 96 + 24] = ord(kind)
        add(directory, "aea-" + kind, bytes(unsupported))

    # The same payload in segments of LZFSE data (they need the library).
    add(directory, "aea-lzfse", aea.build(notime, 4096, 4,
                                          compression="lzfse"),
        plain, lss, cat, raw=notime)

    # A byte of a stored segment is wrong, so that its SHA-256 is.
    raw = aea.build(notime, 4096, 4, raw=True)
    at = raw.find(entries[-1].data[1000:1032])
    assert at > 0
    damaged = bytearray(raw)
    damaged[at] ^= 0xff
    add(directory, "aea-bad-segment", bytes(damaged), plain, lss)


# pbzx

def pbzx_cases(directory):
    entries = tree()
    plain, lss = generic_listing(entries, "./")
    cat = cat_lines(entries, "")
    payload = newc(cpio_entries(entries))
    add(directory, "pbzx", pbzx.stream(pbzx.chunk_bytes(payload, 16384)),
        plain, lss, cat,
        raw=payload, info=["chunks: %d" % ((len(payload) + 16383) // 16384),
                           "%d bytes decoded" % len(payload),
                           "content: a cpio archive"])
    odc = cpio_odc(cpio_entries(entries))
    add(directory, "pbzx-odc", pbzx.stream(pbzx.chunk_bytes(odc, 5000)),
        plain, lss, cat, raw=odc)
    # Raw chunks (stored as they are) and one chunk.
    add(directory, "pbzx-raw", pbzx.stream(pbzx.chunk_bytes(odc, 9000,
                                                            raw=True)),
        plain, lss, cat, raw=odc)
    add(directory, "pbzx-one-chunk", pbzx.stream(pbzx.chunk_bytes(odc,
                                                                  1 << 20)),
        plain, lss, cat, raw=odc)
    # Hard links as in an .xip: later links have the placeholder.
    data = common.text_bytes("link", 500)
    canary = b"NULLcanary" + bytes(len(data) - 10)
    links = cpio_odc([dict(name="a", mode=0o100644, data=data, uid=501,
                           gid=20, mtime=1700000000, ino=9, dev=1, nlink=2),
                      dict(name="b", mode=0o100644, data=canary, uid=501,
                           gid=20, mtime=1700000000, ino=9, dev=1, nlink=2)])
    add(directory, "pbzx-links", pbzx.stream(pbzx.chunk_bytes(links, 300)),
        raw=links)
    # A pbzx stream whose content is not a cpio archive.
    text = common.text_bytes("notcpio", 50000)
    add(directory, "pbzx-text", pbzx.stream(pbzx.chunk_bytes(text, 16384)),
        raw=text, info=["content: neither a cpio archive nor an Apple Archive "
              "stream"])
    for magic in (b"pbze", b"pbzz"):
        add(directory, magic.decode() + "-empty", pbzx.stream([], 64, magic))
    # A sparse file puts the stored length just above the decoder limit, with a
    # decoded length that allows it.
    stored = (256 << 20) + 1
    with open(os.path.join(directory, "pbzz-large.in"), "wb") as f:
        f.write(b"pbzz" + struct.pack(">QQQ", 64, 256 << 20, stored))
        f.truncate(28 + stored)
    add(directory, "pbzx-empty", pbzx.stream([]), raw=b"")
    stream = pbzx.stream(pbzx.chunk_bytes(payload, 16384))
    add(directory, "pbzx-cut", stream[:len(stream) // 2])

    # Streams of "aa archive -a <algorithm>": the same layout with another
    # letter. Apple Archive streams inside; zlib, LZFSE (stored and LZVN
    # blocks) and a compression that is not read (LZ4). A cpio archive in
    # zlib chunks.
    def kind_stream(letter, data, encode, size=20000):
        chunks = []
        for start in range(0, len(data), size):
            piece = data[start:start + size]
            packed = encode(piece)
            if len(packed) >= len(piece):
                chunks.append((len(piece), piece, True))
            else:
                chunks.append((len(piece), packed, False))
        return pbzx.stream(chunks, 4 << 20, b"pbz" + letter)

    archive = aar_stream(entries)
    plain_aar, lss_aar = generic_listing(entries)
    cat_aar = cat_lines(entries)
    add(directory, "pbzz-aar", kind_stream(b"z", archive, zlib.compress),
        plain_aar, lss_aar, cat_aar, raw=archive,
        info=["format: pbzz stream (zlib chunks)",
              "content: an Apple Archive stream"])
    add(directory, "pbze-aar", kind_stream(b"e", archive, lzfse.encode),
        plain_aar, lss_aar, cat_aar, raw=archive,
        info=["format: pbze stream (LZFSE chunks)"])
    # A non-default nominal size, a compressed chunk and a raw tail.
    block = b"abc" * 1000
    tail = b"raw tail"
    for magic, encode in ((b"pbzx", lzma.compress), (b"pbzz", zlib.compress),
                          (b"pbze", lzfse.encode)):
        packed = encode(block)
        assert len(packed) < len(block)
        chunks = [(len(block), packed, False), (len(tail), tail, True)]
        add(directory, magic.decode() + "-mixed",
            pbzx.stream(chunks, len(block), magic), raw=block + tail)

    mixed = [(64, archive[:64], True), (64, b"bv41", False)]
    add(directory, "pbz4-mixed", pbzx.stream(mixed, 64, b"pbz4"))
    add(directory, "pbz4-aar", kind_stream(b"4", archive,
                                           lambda d: b"bv41" + bytes(50)),
        raw=archive)
    plain_c, lss_c = generic_listing(entries, "./")
    add(directory, "pbzz-cpio", kind_stream(b"z", payload, zlib.compress),
        plain_c, lss_c, cat_lines(entries, ""), raw=payload)


    # The first chunks are shorter than the magic, which spans two or
    # three chunks: raw and compressed ones, cpio and Apple Archive.
    def xz(piece):
        return lzma.compress(piece, format=lzma.FORMAT_XZ,
                             check=lzma.CHECK_NONE)

    def pack(data, sizes, encode, raw_head, letter=b"x"):
        chunks = []
        start = 0
        for index, size in enumerate(sizes + [len(data) - sum(sizes)]):
            piece = data[start:start + size]
            start += size
            if index < len(sizes) and raw_head:
                chunks.append((len(piece), piece, True))
            else:
                chunks.append((len(piece), encode(piece), False))
        return pbzx.stream(chunks, 4 << 20, b"pbz" + letter)

    cases = (("pbzx-split-odc-raw", odc, [1, 2], xz, True, b"x", True),
             ("pbzx-split-odc-xz", odc, [3], xz, False, b"x", True),
             ("pbzx-split-newc-xz", payload, [1, 1, 1, 1], xz, False, b"x",
              True),
             ("pbzz-split-odc", odc, [2, 2], zlib.compress, False, b"z",
              True),
             ("pbzx-split-aar-raw", archive, [1, 1], xz, True, b"x", False),
             ("pbzz-split-aar", archive, [2], zlib.compress, False, b"z",
              False),
             ("pbze-split-aar", archive, [1, 2], lzfse.encode, False, b"e",
              False))

    for name, data, sizes, encode, raw_head, letter, is_cpio in cases:
        add(directory, name, pack(data, sizes, encode, raw_head, letter),
            plain_c if is_cpio else plain_aar,
            lss_c if is_cpio else lss_aar,
            cat_lines(entries, "") if is_cpio else cat_aar, raw=data)


# gzip, xz, bzip2

def stream_cases(directory):
    text = common.text_bytes("gz", 100000)
    add(directory, "gzip", gzip.compress(text, 6, mtime=0), raw=text,
        info=["format: gzip stream", "%d bytes decoded" % len(text)])
    good = gzip.compress(text, 6, mtime=0)
    damaged = bytearray(good)
    damaged[-8] ^= 1  # the CRC-32
    add(directory, "gzip-bad-crc", bytes(damaged))
    add(directory, "xz", lzma.compress(text), raw=text,
        info=["format: xz stream", "check: CRC-64",
              "%d bytes decoded" % len(text)])
    add(directory, "bzip2", bz2.compress(text), raw=text,
        info=["format: bzip2 stream", "block size: 900 kB",
              "%d bytes decoded" % len(text)])
    # Several streams one after the other; xz allows padding between them.
    add(directory, "xz-multi", lzma.compress(text[:1000]) + bytes(8) +
        lzma.compress(text[1000:], check=lzma.CHECK_SHA256),
        raw=text, info=["format: xz stream"])
    add(directory, "bzip2-multi", bz2.compress(text[:1000]) +
        bz2.compress(text[1000:], 1), raw=text, info=["format: bzip2 stream"])
    packed = bytearray(lzma.compress(text))
    packed[len(packed) // 2] ^= 0x55
    add(directory, "xz-bad-data", bytes(packed))
    packed = bytearray(bz2.compress(text))
    packed[len(packed) // 2] ^= 0x55
    add(directory, "bzip2-bad-data", bytes(packed))
    add(directory, "xz-cut", lzma.compress(text)[:-20])
    add(directory, "bzip2-cut", bz2.compress(text)[:-20])


# XAR

def iso(seconds):
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(seconds))


def xar_archive(entries, compress_paths=(), bad_checksum=None,
                links=None, signature=False, raw_links=None, bzip_paths=(),
                bad_archived=None, xz_paths=(), lzma_paths=(),
                size_lie=None, unknown_paths=(), no_checksums=False):
    """A XAR archive of the model; the members in 'compress_paths' are
    zlib-compressed, those in 'bzip_paths', 'xz_paths' and 'lzma_paths' use
    that encoding. 'size_lie' is a path whose <size> is one too large,
    'unknown_paths' have an encoding that is not known. 'links' maps a path
    to the path of the entry that it is a hard link to."""
    heap = bytearray(20)
    ids = {}
    for i, e in enumerate(entries):
        ids[e.path] = i + 1
    links = links or {}
    raw_links = raw_links or {}

    def element(e):
        base = e.path.split("/")[-1]
        name = base.replace("&", "&amp;").replace("<", "&lt;")
        kind = {"dir": "directory", "file": "file",
                "symlink": "symlink"}[e.kind]
        text = ['<file id="%d"><name>%s</name>' % (ids[e.path], name)]
        data = e.data if e.kind == "file" else None
        if e.path in raw_links:
            text.append('<type link="%s">hardlink</type>' %
                        raw_links[e.path])
            data = None
        elif e.path in links:
            text.append('<type link="%d">hardlink</type>' %
                        ids[links[e.path]])
            data = None
        elif e.path in links.values():
            text.append('<type link="original">hardlink</type>')
        else:
            text.append("<type>%s</type>" % kind)
        if e.kind == "symlink":
            text.append('<link type="file">%s</link>' % e.link)
        text.append("<mode>%04o</mode><uid>%d</uid><gid>%d</gid><mtime>%s"
                    "</mtime>" % (e.perm, e.uid, e.gid, iso(e.mtime)))
        encoded = (compress_paths, bzip_paths, xz_paths, lzma_paths,
                   unknown_paths)
        if data is not None and (data or any(e.path in p for p in encoded)):
            packed = data
            style = "application/octet-stream"
            if e.path in compress_paths:
                packed = zlib.compress(data)
                style = "application/x-gzip"
            elif e.path in bzip_paths:
                packed = bz2.compress(data)
                style = "application/x-bzip2"
            elif e.path in xz_paths:
                packed = lzma.compress(data)
                style = "application/x-xz"
            elif e.path in lzma_paths:
                packed = lzma.compress(data, format=lzma.FORMAT_ALONE)
                style = "application/x-lzma"
            elif e.path in unknown_paths:
                style = "application/x-unknown"
            digest = hashlib.sha1(data).hexdigest()
            archived = hashlib.sha1(packed).hexdigest()
            if e.path == bad_checksum:
                digest = "0" * 40
            if e.path == bad_archived:
                archived = "0" * 40
            declared = len(data) + (1 if e.path == size_lie else 0)
            checksums = "" if no_checksums else (
                '<extracted-checksum style="sha1">%s</extracted-checksum>'
                '<archived-checksum style="sha1">%s</archived-checksum>' %
                (digest, archived))
            text.append(
                "<data><length>%d</length><offset>%d</offset><size>%d"
                '</size><encoding style="%s"/>%s</data>' %
                (len(packed), len(heap), declared, style, checksums))
            heap.extend(packed)
        for child in entries:
            if "/".join(child.path.split("/")[:-1]) == e.path and \
                    child.path != e.path:
                text.extend(element(child))
        text.append("</file>")
        return text

    toc = ['<?xml version="1.0" encoding="UTF-8"?><xar><toc><checksum '
           'style="sha1"><offset>0</offset><size>20</size></checksum>']
    if signature:
        toc.append('<signature style="RSA"><offset>20</offset><size>0'
                   "</size></signature>")
    for e in entries:
        if "/" not in e.path:
            toc.extend(element(e))
    toc.append("</toc></xar>")
    text = "".join(toc).encode("utf-8")
    packed = zlib.compress(text)
    heap[:20] = hashlib.sha1(packed).digest()
    header = struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed), len(text), 1)
    return header + packed + bytes(heap)


def xar_document_order(entries):
    """The entries as the table lists them: each directory is followed by
    what is in it."""
    out = []

    def walk(parent):
        for e in entries:
            if "/".join(e.path.split("/")[:-1]) == parent and \
                    (e.path != parent):
                out.append(e)
                walk(e.path)

    walk("")
    return out


def xar_cases(directory):
    entries = xar_document_order(tree())
    cat = cat_lines(entries)
    plain, lss = generic_listing(entries)
    info = ["entries: %d" % len(entries), "signature: none",
            "table checksum: sha1"]
    add(directory, "xar", xar_archive(entries), plain, lss, cat, info=info)

    # Compressed members: ls, -s and cat decode them.
    compressed = ("d/a.txt", "big.bin")
    add(directory, "xar-compressed", xar_archive(entries, compressed), plain,
        lss, cat, info=["encodings: stored=3 zlib=2"])
    # The same members in bzip2, xz and lzma (.lzma).
    add(directory, "xar-encodings",
        xar_archive(entries, bzip_paths=("d/a.txt",), xz_paths=("big.bin",),
                    lzma_paths=("d/tab\tname",)),
        plain, lss, cat,
        info=["encodings: bzip2=1 lzma=1 stored=2 xz=1"])
    # The table has no checksums for them.
    add(directory, "xar-compressed-nosum",
        xar_archive(entries, compressed, no_checksums=True), plain, lss, cat)
    # The checksum of the stored bytes, of the content, and the size are
    # wrong, and an encoding that nobody knows.
    add(directory, "xar-bad-archived",
        xar_archive(entries, compressed, bad_archived="d/a.txt"), plain, lss,
        cat)
    add(directory, "xar-bad-extracted",
        xar_archive(entries, compressed, bad_checksum="d/a.txt"), plain, lss,
        cat)
    add(directory, "xar-bad-size",
        xar_archive(entries, compressed, size_lie="d/a.txt",
                    no_checksums=True), plain, lss, cat)
    add(directory, "xar-unknown-encoding",
        xar_archive(entries, unknown_paths=("d/a.txt",)), plain, lss, cat)

    # A member whose checksum in the table is wrong.
    add(directory, "xar-bad-member", xar_archive(entries,
                                                 bad_checksum="d/a.txt"),
        plain, lss, cat)

    # A signed archive, and hard links.
    add(directory, "xar-signed", xar_archive(entries, signature=True), plain,
        lss, cat, info=["signature: present, not verified (RSA)"])
    pair = [E("one", "file", 0o644, b"shared data"),
            E("two", "file", 0o644, b"shared data")]
    plain = row("one", "file", 0o644, 501, 20, 1700000000, 11, "") + \
        row("two", "hardlink", 0o644, 501, 20, 1700000000, None, "one")
    lss = row("one", "file", 0o644, 501, 20, 1700000000, 11, "",
              sha1(b"shared data")) + \
        row("two", "hardlink", 0o644, 501, 20, 1700000000, None, "one", "")
    add(directory, "xar-hardlinks", xar_archive(pair, links={"two": "one"}),
        plain, lss, cat_lines(pair))
    good = xar_archive(entries)
    add(directory, "xar-cut", good[:60])


# Xcode .xip: a XAR with a stored Content (a pbzx stream of an odc cpio
# archive) and a Metadata member that is compressed with bzip2.

def xip_archive(cpio, chunk_size=16384, bad_archived=False, damage=None):
    chunks = pbzx.chunk_bytes(cpio, chunk_size,
                              raw=False if damage is not None else None)
    stream = bytearray(pbzx.stream(chunks))
    if damage is not None:
        # Breaks the xz magic of one chunk.
        offset = 12
        for i, (size, stored, _) in enumerate(chunks):
            offset += 16
            if i == damage:
                for k in range(0, 6):
                    stream[offset + k] ^= 0x5a
            offset += len(stored)
    members = [E("Content", "file", 0o644, bytes(stream)),
               E("Metadata", "file", 0o644, common.text_bytes("meta", 3000))]
    return xar_archive(members, bzip_paths=("Metadata",),
                       bad_archived="Content" if bad_archived else None)


def xip_cases(directory):
    entries = tree()
    plain, lss = generic_listing(entries, "./")
    cat = cat_lines(entries, "")
    odc = cpio_odc(cpio_entries(entries))
    info = counts(entries)
    add(directory, "xip", xip_archive(odc), plain, lss, cat, raw=odc,
        info=["format: Xcode .xip", "members: 2",
              "chunks: %d" % ((len(odc) + 16383) // 16384),
              "checksum of Content: sha1 "])
    # One chunk only.
    add(directory, "xip-one-chunk", xip_archive(odc, 1 << 20), plain, lss,
        cat, raw=odc)
    add(directory, "xip-bad-sha1", xip_archive(odc, bad_archived=True))
    add(directory, "xip-bad-chunk", xip_archive(odc, damage=2))


# Installer packages: XAR archives with Bom, PackageInfo, Payload and Scripts
# (flat component package) or Distribution, Resources and a directory
# <name>.pkg for each component (product archive). Payload and Scripts are
# cpio archives in gzip, xz, bzip2, pbzx or plain form. The commands show a
# member that is a cpio archive as a directory with its tree.

def payload_bytes(ents, kind, newc_format=False, root=True,
                  root_mtime=1700000300):
    """The cpio archive of 'ents' (names with "./", and "." first if 'root')
    in the form 'kind'."""
    items = []
    if root:
        items.append(dict(name=".", mode=0o040755, data=b"", uid=501,
                          gid=20, mtime=root_mtime, ino=999, dev=7))
    items += cpio_entries(ents)
    raw = newc(items) if newc_format else cpio_odc(items)
    if kind == "plain":
        return raw
    if kind == "gzip":
        return gzip.compress(raw, 6, mtime=0)
    if kind == "xz":
        return lzma.compress(raw)
    if kind == "bzip2":
        return bz2.compress(raw)
    if kind == "pbzx":
        return pbzx.stream(pbzx.chunk_bytes(raw, 4096))
    raise ValueError(kind)


def pkg_view(xar_entries, parts):
    """The listing of a package: each member of 'parts' (path -> (entries of
    its archive, whether the archive has an entry "." and its time)) is a
    directory with the tree of its archive."""
    view = []
    for e in xar_entries:
        if e.path not in parts:
            view.append(e)
            continue
        ents, root, root_mtime = parts[e.path]
        start = len(view)
        view.append(E(e.path, "dir", 0o755, mtime=root_mtime if root
                      else e.mtime, uid=501 if root else 0,
                      gid=20 if root else 0))
        for sub in ents:
            view.append(E(e.path + "/" + sub.path, sub.kind, sub.perm,
                          sub.data, sub.link, sub.uid, sub.gid, sub.mtime))
        if not root:
            view.append(view.pop(start))
    return view


def text_member(path, text):
    return E(path, "file", 0o644, text.encode("utf-8") if isinstance(
        text, str) else text)


def scripts_entries():
    return [E("preinstall", "file", 0o755, b"#!/bin/sh\nexit 0\n"),
            E("postinstall", "file", 0o755, b"#!/bin/sh\necho done\n")]


def flat_package(payload_kind="gzip", scripts_kind="gzip",
                 payload_name="Payload"):
    """(archive, view entries) of a flat component package."""
    model = tree()
    scripts = scripts_entries()
    members = [text_member("Bom", common.random_bytes("bom", 300)),
               text_member("PackageInfo", "<pkg-info format-version=\"2\"/>"),
               E(payload_name, "file", 0o644,
                 payload_bytes(model, payload_kind, newc_format=True)),
               E("Scripts", "file", 0o644,
                 payload_bytes(scripts, scripts_kind, root=False))]
    view = pkg_view(members, {payload_name: (model, True, 1700000300),
                              "Scripts": (scripts, False, 1700000000)})
    return xar_archive(members), view


def product_archive():
    model = tree()
    scripts = scripts_entries()
    small = [E("a", "file", 0o644, b"bar a"), E("sub", "dir", 0o755),
             E("sub/b", "file", 0o600, b"bar b")]
    members = [
        text_member("Distribution", "<installer-gui-script/>"),
        E("Resources", "dir", 0o755),
        E("Resources/en.lproj", "dir", 0o755),
        text_member("Resources/en.lproj/Localizable.strings", "\"a\" = \"b\";"),
        E("Foo.pkg", "dir", 0o755),
        text_member("Foo.pkg/Bom", common.random_bytes("bom2", 200)),
        text_member("Foo.pkg/PackageInfo", "<pkg-info/>"),
        E("Foo.pkg/Payload", "file", 0o644, payload_bytes(model, "pbzx")),
        E("Foo.pkg/Scripts", "file", 0o644, payload_bytes(
            scripts, "xz", newc_format=True)),
        E("Bar.pkg", "dir", 0o755),
        text_member("Bar.pkg/PackageInfo", "<pkg-info/>"),
        E("Bar.pkg/Payload", "file", 0o644, payload_bytes(
            small, "bzip2", newc_format=True)),
    ]
    ordered = xar_document_order(members)
    view = pkg_view(ordered, {"Foo.pkg/Payload": (model, True, 1700000300),
                              "Foo.pkg/Scripts": (scripts, True, 1700000300),
                              "Bar.pkg/Payload": (small, True, 1700000300)})
    return xar_archive(ordered), view


def pkg_cases(directory):
    cases = [("pkg-flat",) + flat_package(),
             ("pkg-flat-xz-plain",) + flat_package("xz", "plain"),
             ("pkg-flat-pbzx-bzip2",) + flat_package("pbzx", "bzip2"),
             ("pkg-product",) + product_archive(),
             ("pkg-large",) + flat_package(
                 payload_name="LargeSegmentedPayload")]
    for name, data, view in cases:
        plain, lss = generic_listing(view)
        add(directory, name, data, plain, lss, cat_lines(view),
            info=["format: installer package (XAR archive)"])

    # A Payload that is not a cpio archive, one that the XAR archive
    # compresses and an empty one stay files.
    model = tree()
    odc = payload_bytes(model, "gzip")
    members = [text_member("PackageInfo", "<pkg-info/>"),
               E("Payload", "file", 0o644, gzip.compress(
                   common.text_bytes("pkgtext", 5000), 6, mtime=0)),
               E("Scripts", "file", 0o644, odc)]
    plain, lss = generic_listing(members)
    add(directory, "pkg-opaque",
        xar_archive(members, compress_paths=("Scripts",)), plain, lss,
        cat_lines(members))
    # An archive without entries is a directory, too.
    members = [text_member("PackageInfo", "<pkg-info/>"),
               E("Payload", "file", 0o644, cpio_odc([]))]
    view = pkg_view(members, {"Payload": ([], False, 1700000000)})
    plain, lss = generic_listing(view)
    add(directory, "pkg-empty-payload", xar_archive(members), plain, lss,
        cat_lines(view))
    # A cpio archive that is cut off in the middle.
    good = payload_bytes(model, "gzip")
    members = [text_member("PackageInfo", "<pkg-info/>"),
               E("Payload", "file", 0o644, good[:len(good) // 2])]
    add(directory, "pkg-cut-payload", xar_archive(members))
    add(directory, "pkg-bad-payload", xar_archive(
        [members[0], E("Payload", "file", 0o644, good[:20] + b"x" * 100)]))


# Disk images

def apfs_model(name="Fixture", marker=b"", **kw):
    """The files of the APFS cases, on a volume of the APFS writer. The names
    have no control characters: the expected listing does not escape them."""
    v = apfs.Volume(name, **kw)
    v.add("d", "dir", mode=0o755)
    v.add("d/a.txt", content=common.text_bytes("a", 3000) + marker)
    v.add("d/empty", mode=0o600)
    v.add("d/run", content=b"\xcf\xfa\xed\xfe", mode=0o4755, uid=0, gid=0)
    v.add("d/lnk", "symlink", target="a.txt", mode=0o777)
    v.add("big.bin", content=common.random_bytes("big", 70000),
          mtime=1700000100 * apfs.SECOND)
    v.add("two", link="d/a.txt")
    v.add("packed", content=common.text_bytes("packed", 70000),
          compress="zlib-rsrc")
    v.add("inline", content=common.text_bytes("inline", 2000),
          compress="lzvn-attr")
    v.add("fork", content=b"data fork\n",
          attrs=[(apfs.RSRC_ATTR, common.text_bytes("rsrc", 9000))])
    return v


def apfs_disk(volumes, **kw):
    return apfs.Container(volumes, **kw).build()


def mixed_disk(volume, container):
    """An Apple partition map with an HFS+ volume and an APFS container."""
    block = hfsdisk.BLOCK
    sizes = [len(volume) // block, len(container) // block]
    starts = [8, 8 + sizes[0]]
    disk = bytearray((starts[1] + sizes[1]) * block)
    struct.pack_into(">2sHIH", disk, 0, b"ER", block, len(disk) // block, 0)
    parts = [(b"Apple", b"Apple_partition_map", 1, 3),
             (b"Macintosh", b"Apple_HFS", starts[0], sizes[0]),
             (b"Container", b"Apple_APFS", starts[1], sizes[1])]
    for i, (name, kind, start, count) in enumerate(parts):
        struct.pack_into(">2sHIII32s32s", disk, (i + 1) * block, b"PM", 0,
                         len(parts), start, count, name, kind)
    disk[starts[0] * block:starts[0] * block + len(volume)] = volume
    disk[starts[1] * block:starts[1] * block + len(container)] = container
    return bytes(disk)


def apfs_listed(directory, name, volume, data, info=None):
    """A case with the expectations of "ls", "ls -s" and "cat" of the
    volume, which the writer of the container gave."""
    lss = volume.listing()
    plain = ""
    cat = []
    for line in lss.splitlines(True):
        fields = line.rstrip("\n").split("\t")
        if fields[1] == "file":
            cat.append("\t".join([fields[0], "sha1", fields[9]]))
            fields[9] = ""
        elif fields[1] == "dir":
            cat.append("\t".join([fields[0], "dir"]))
        else:
            cat.append("\t".join([fields[0], "symlink", fields[9]]))
        plain += "\t".join(fields) + "\n"
    add(directory, name, data, plain, lss, "\n".join(cat) + "\n", info=info)


def apfs_partition_cases(directory, good):
    """Disks with two partitions of the type Apple_APFS: with a damaged
    container next to one that can be read, with one container in both, and
    with a container whose first blocks cannot be decompressed."""
    block = hfsdisk.BLOCK
    count = len(good) // block
    other = apfs_disk([apfs_model("Other")])
    assert len(other) == len(good)

    def disk(first, second, starts):
        data = bytearray((8 + 2 * count) * block)
        struct.pack_into(">2sHIH", data, 0, b"ER", block, len(data) // block,
                         0)
        for i, start in enumerate(starts):
            struct.pack_into(">2sHIII32s32s", data, (i + 1) * block, b"PM", 0,
                             len(starts), start, count, b"Container",
                             b"Apple_APFS")
        data[8 * block:(8 + count) * block] = first
        data[(8 + count) * block:] = second
        return bytes(data)

    def image(data, chunks):
        return udif.build(data, [("Disk", 0, 0,
                                  [("zlib", n) for n in chunks])])

    damaged = bytearray(good)
    damaged[200] ^= 1
    whole = [8 + 2 * count]
    add(directory, "udif-apfs-one-damaged", image(
        disk(bytes(damaged), other, (8, 8 + count)), whole))
    # The magic number is damaged, only the type of the partition is left.
    damaged[32] ^= 1
    add(directory, "udif-apfs-no-magic", image(
        disk(bytes(damaged), bytes(len(good)), (8,)), whole))
    add(directory, "udif-apfs-overlap", image(
        disk(good, other, (8, 8)), whole))
    # A chunk with the start of the container that is not zlib data.
    data = disk(good, bytes(len(good)), (8,))
    dmg = bytearray(image(data, [8, count, count]))
    start = len(zlib.compress(data[:8 * block]))
    dmg[start:start + 20] = b"\xff" * 20
    add(directory, "udif-apfs-bad-chunk", bytes(dmg))


def apfs_cases(directory):
    """APFS containers: without a disk image around them, in a UDIF image
    with a GUID partition table, with several volumes, sealed, next to an HFS+
    volume and damaged."""
    plain = apfs_model()
    raw = apfs_disk([plain])
    apfs_listed(directory, "apfs-raw", plain, raw, info=[
        "format: APFS container", "volume 0: 'Fixture', role none, "
        "case-insensitive, not encrypted, not sealed"])
    apfs_listed(directory, "udif-apfs", plain, apfs.udif_image(raw), info=[
        "partition 0: APFS container, blocks of 4096 bytes",
        "volume 0: 'Fixture', role none, case-insensitive, not encrypted, "
        "not sealed"])
    sealed = apfs_model(sealed=True, case_sensitive=True, role=1)
    apfs_listed(directory, "apfs-sealed", sealed, apfs_disk([sealed]), info=[
        "volume 0: 'Fixture', role System, case-sensitive, not encrypted, "
        "sealed (the signature of the root hash is not checked)"])

    add(directory, "udif-apfs-two", apfs.udif_image(apfs_disk(
        [apfs_model("First"), apfs_model("Second", marker=b"2")])), info=[
            "volume 0: 'First'", "volume 1: 'Second'"])
    add(directory, "apfs-twins", apfs_disk(
        [apfs_model("Twin"), apfs_model("Twin", marker=b"2")]))
    add(directory, "apfs-encrypted", apfs_disk(
        [apfs_model("Locked", encrypted=True), apfs_model("Open")]), info=[
            "volume 0: 'Locked', role none, case-insensitive, encrypted, "
            "not sealed; cannot be read: the volume is encrypted"])
    add(directory, "apfs-encrypted-only",
        apfs_disk([apfs_model("Locked", encrypted=True)]))
    add(directory, "apfs-fusion",
        apfs_disk([plain], nx_incompat=apfs.NX_VERSION2 | apfs.NX_FUSION))

    for name, image in apfs.refused_disks():
        add(directory, "udif-apfs-" + name, image)

    # A byte of a file of a sealed volume is changed, and of the seal.
    changed = apfs_model(sealed=True)
    image = bytearray(apfs_disk([changed]))
    image[changed.item("big.bin").extents[0][2] * apfs.BS] ^= 1
    add(directory, "apfs-data-changed", bytes(image))
    add(directory, "apfs-broken-seal", apfs_disk(
        [apfs_model(sealed=True, broken_xid=apfs.XID - 3)]),
        info=["broken seal, changed by transaction 97"])

    lzfse_volume = apfs.Volume("Fixture")
    lzfse_volume.add("packed", content=common.text_bytes("lz", 3000),
                     compress="lzfse-attr")
    add(directory, "apfs-lzfse", apfs_disk([lzfse_volume]))

    # A hole can have any size.
    huge = apfs_model()
    size = (1 << 56) - apfs.BS
    huge.extents_hook = lambda item, extents: \
        [(0, size, 0)] if item.path == "big.bin" else extents

    def huge_size(item, fields):
        if item.path == "big.bin":
            fields["xf"] = [(apfs.XF_DSTREAM, 0x20,
                             struct.pack("<QQQQQ", size, size, 0, 0, 0))]
    huge.inode_hook = huge_size
    add(directory, "apfs-huge-hole", apfs_disk([huge]))

    apfs_partition_cases(directory, raw)

    # Only the magic number: a damaged container, in a partition of an Apple
    # map and as a whole file. And a disk without a file system.
    magic = bytearray(64 * hfsdisk.BLOCK)
    magic[32:36] = b"NXSB"
    empty = bytes(len(magic))
    disks = (("apfs-magic", hfsdisk.apm_disk(bytes(magic), True)),
             ("no-volume", hfsdisk.apm_disk(empty, True)))
    for name, disk in disks:
        add(directory, "udif-" + name, udif.build(
            disk, [("Disk", 0, 0, [("zlib", len(disk) // hfsdisk.BLOCK)])]))
    add(directory, "apfs-magic", bytes(magic))

    model = hfsplus.hfsx_model()
    disk = mixed_disk(model.build(), raw)
    add(directory, "udif-mixed", udif.build(
        disk, [("Disk", 0, 0, [("zlib", len(disk) // hfsdisk.BLOCK)])]),
        lss=model.listing())
    add(directory, "udif-mixed-apfs", udif.build(
        disk, [("Disk", 0, 0, [("zlib", len(disk) // hfsdisk.BLOCK)])]),
        lss=plain.listing())


def hfs_image(model, kind="zlib", wrapper=False):
    """The UDIF image of a volume model: (dmg, disk, volume)."""
    volume = model.build(wrapper=wrapper)
    assert len(volume) % hfsdisk.BLOCK == 0
    disk = hfsdisk.apm_disk(volume, True)
    dmg = udif.build(disk, [("Disk (Apple_HFS : 0)", 0, 0,
                             [(kind, len(disk) // hfsdisk.BLOCK)])])
    return dmg, disk, volume


def hfs_case(directory, name, model, kind="zlib"):
    dmg, disk, volume = hfs_image(model, kind)
    lss = model.listing()
    plain = ""
    cat = []
    for line in lss.splitlines(True):
        fields = line.rstrip("\n").split("\t")
        if fields[1] == "file":
            if not fields[9].startswith("ERROR"):
                cat.append("\t".join([fields[0], "sha1", fields[9]]))
            fields[9] = ""
        plain += "\t".join(fields) + "\n"
    add(directory, name, dmg, plain, lss, "\n".join(cat) + "\n",
        info=["format: UDIF disk image", "partition 2: apm Apple_HFS "
              "'Macintosh'"])
    Case(directory, name).put(".part2", volume)
    return dmg, disk, plain, lss, cat


def macbinary_of(dmg):
    """A MacBinary file: the header, the data fork padded to 128 bytes."""
    name = b"Fixture.dmg"
    header = bytearray(128)
    header[1] = len(name)
    header[2:2 + len(name)] = name
    header[65:69] = b"dmg "
    header[69:73] = b"ddsk"
    header[83:87] = struct.pack(">I", len(dmg))
    header[91:95] = struct.pack(">I", 3000000000)
    header[95:99] = struct.pack(">I", 3000000100)
    header[102:106] = b"mBIN"
    header[122] = 130
    header[123] = 129
    header[124:126] = struct.pack(">H", binascii.crc_hqx(bytes(header[:124]),
                                                         0))
    padded = dmg + bytes(-len(dmg) % 128)
    return bytes(header) + padded


def hfs_cases(directory):
    dmg, disk, plain, lss, cat = hfs_case(directory, "udif",
                                          hfsplus.hfsx_model())
    hfs_case(directory, "udif-full", hfsplus.model())
    # The same files in a volume inside an HFS wrapper.
    add(directory, "udif-wrapper",
        hfs_image(hfsplus.model(), wrapper=True)[0])
    # Hard links of directories. The expectations are lines, so no name with
    # a CR.
    hfs_case(directory, "udif-dirlinks",
             hfsplus.directory_link_model(cr_names=False))
    # The same volume in blocks of LZFSE data (ULFO, they need the library).
    hfs_case(directory, "udif-lzfse", hfsplus.hfsx_model(), "lzfse")
    # The same volume in blocks that are xz streams (ULMO).
    hfs_case(directory, "udif-lzma", hfsplus.hfsx_model(), "lzma")
    add(directory, "udif-disk", disk)
    # The length of the property list in the trailer is beyond the file.
    bad = bytearray(dmg)
    bad[-512 + 224:-512 + 232] = (1 << 40).to_bytes(8, "big")
    add(directory, "udif-bad", bytes(bad))

    header_and_fork = macbinary_of(dmg)
    add(directory, "macbinary", header_and_fork, plain, lss,
        "\n".join(cat) + "\n", raw=dmg,
        info=["format: MacBinary file (version 130, with the mBIN signature)",
              "name: Fixture.dmg", "type: 'dmg ', creator: 'ddsk'",
              "data fork: %d bytes at 128" % len(dmg),
              "created: %d, modified: %d (Unix time)" % (
                  3000000000 - 2082844800, 3000000100 - 2082844800)])


def write(directory):
    from . import extract
    os.makedirs(directory, exist_ok=True)
    extract.write(directory)
    cpio_cases(directory)
    aar_cases(directory)
    pbzx_cases(directory)
    stream_cases(directory)
    xar_cases(directory)
    xip_cases(directory)
    pkg_cases(directory)
    hfs_cases(directory)
    apfs_cases(directory)
    add(directory, "unknown", common.random_bytes("unknown", 3000))
    add(directory, "empty", b"")
    add(directory, "short", b"ab")
