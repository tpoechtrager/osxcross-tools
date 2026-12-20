# Test data for image/udif: UDIF disk images that a small writer makes from a
# known disk, with every block type, several block tables, a gap that no block
# covers, a data fork that does not start at 0, and broken images. The
# expected output is the disk that the writer was given; for the broken
# images it is "error" (opening or reading the whole disk must fail). The
# compressed blocks are made by Python's zlib and bz2 and by the ADC encoder
# of fixtures/adc.py.

import bz2
import lzma
import plistlib
import random
import struct
import zlib

from . import adc, common, lzfse

TYPE = {"zero": 0, "raw": 1, "ignore": 2, "adc": 0x80000004,
        "zlib": 0x80000005, "bzip2": 0x80000006,
        # Two bzip2 streams one after the other, and one with junk after it
        "bzip2x2": 0x80000006, "bzip2tail": 0x80000006,
        "lzfse": 0x80000007,
        "lzma": 0x80000008, "comment": 0x7ffffffe, "end": 0xffffffff}


def adc_pack(data):
    e = adc.Encoder()
    i = 0
    while i < len(data):
        run = 1
        while i + run < len(data) and data[i + run] == data[i] and run < 66:
            run += 1
        if run >= 5:
            e.literal(data[i:i + 1])
            e.copy(run - 1, 1)
            i += run
        else:
            j = i + run
            while j < len(data) and (j + 4 >= len(data) or
                                     len(set(data[j:j + 5])) > 1):
                j += 1
            e.literal(data[i:j])
            i = j
    return bytes(e.out)


def pack(kind, data):
    if kind == "zlib":
        return zlib.compress(data, 6)
    if kind == "bzip2":
        return bz2.compress(data)
    if kind == "bzip2x2":
        half = len(data) // 2
        return bz2.compress(data[:half]) + bz2.compress(data[half:])
    if kind == "bzip2tail":
        return bz2.compress(data) + b"junk after the stream"
    if kind == "lzma":
        return lzma.compress(data)
    if kind == "lzfse":
        return lzfse.encode(data)
    if kind == "adc":
        return adc_pack(data)
    if kind == "raw":
        return data
    return b""


def mish(first, count, data_offset, chunks):
    """chunks: (type code, sector (relative), sectors, offset, length)."""
    out = bytearray(b"mish")
    out += struct.pack(">IQQQII", 1, first, count, data_offset, 2048, 0)
    out += bytes(24)
    out += struct.pack(">II", 2, 32) + bytes(128)  # a checksum we do not check
    out += struct.pack(">I", len(chunks) + 1)
    for t, sec, secs, off, ln in chunks:
        out += struct.pack(">IIQQQQ", t, 0, sec, secs, off, ln)
    out += struct.pack(">IIQQQQ", TYPE["end"], 0, count, 0, 0, 0)
    return bytes(out)


def koly(data_off, data_len, xml_off, xml_len, sectors):
    k = bytearray(512)
    k[0:4] = b"koly"
    struct.pack_into(">IIIQQQQQII", k, 4, 4, 512, 1, 0, data_off, data_len,
                     0, 0, 1, 1)
    struct.pack_into(">QQ", k, 216, xml_off, xml_len)
    struct.pack_into(">I", k, 488, 1)
    struct.pack_into(">Q", k, 492, sectors)
    return bytes(k)


def build(disk, tables, lead=0, use_base=True, xml_override=None,
          extra=None):
    """tables: list of (name, id, first sector, [(kind, sectors), ...]).
    Returns the image. 'lead' bytes of junk precede the data fork. With
    'use_base' the block offsets of a table are relative to the place in the
    data fork where its data starts (the "data offset" of the table, which
    the old images of Xcode 2 use), else the data offset is 0."""
    fork = bytearray()
    blkx = []
    for name, tid, first, plan in tables:
        chunks = []
        sec = 0
        base = len(fork) if use_base else 0
        for kind, secs in plan:
            raw = disk[(first + sec) * 512:(first + sec + secs) * 512]
            if kind in ("zero", "ignore"):
                assert not any(raw)
            payload = pack(kind, raw)
            off = len(fork)
            fork += payload
            chunks.append((TYPE[kind], sec, secs,
                           off - base if kind not in ("zero", "ignore")
                           else 0, len(payload)))
            sec += secs
        data = mish(first, sec, base, chunks)
        blkx.append({"Attributes": "0x0050", "CFName": name, "Data": data,
                     "ID": str(tid), "Name": name})
    if extra:
        blkx = extra(blkx)
    xml = xml_override
    if xml is None:
        xml = plistlib.dumps({"resource-fork": {"blkx": blkx, "plst": []}})
    body = bytes(lead) + bytes(fork)
    return body + xml + koly(lead, len(fork), len(body), len(xml),
                             len(disk) // 512)


def make_disk(sectors, seed):
    rnd = random.Random(seed)
    disk = bytearray()
    text = common.text_bytes(seed, 600 * 512)
    for s in range(sectors):
        kind = s // 8 % 5
        if kind == 0:
            disk += bytes(512)
        elif kind == 1:
            disk += text[(s % 600) * 512:(s % 600 + 1) * 512]
        elif kind == 2:
            disk += bytes([s & 255]) * 512
        elif kind == 3:
            disk += bytes(rnd.getrandbits(8) for _ in range(512))
        else:
            disk += (b"abcdefgh" * 64)
    return bytes(disk)


def write(directory):
    m = common.Manifest(directory)

    # 40 sectors per kind of block, a table for each partition.
    disk = bytearray(make_disk(400, "udif"))
    disk[8 * 512:48 * 512] = bytes(40 * 512)        # for the zero blocks
    disk[300 * 512:340 * 512] = bytes(40 * 512)     # for the ignore blocks
    disk = bytes(disk)
    tables = [
        ("Driver Descriptor Map (DDM : 0)", -1, 0, [("raw", 8)]),
        ("Mac (Apple_HFS : 1)", 0, 8, [("zero", 40), ("zlib", 50),
                                       ("bzip2", 50), ("adc", 50),
                                       ("raw", 30), ("comment", 0)]),
        ("Rest (Apple_Free : 2)", 1, 228, [("raw", 72)]),
        ("Ignore (Apple_Free : 3)", 2, 300, [("ignore", 40)]),
    ]
    tables.append(("Tail (Apple_Free : 4)", 3, 340, [("zlib", 60)]))
    image = build(disk, tables)
    m.add("all-types", "udif", image, disk)

    image = build(disk, tables, lead=1000, use_base=False)
    m.add("data-fork-offset", "udif", image, disk)

    image = build(disk, [("One (Apple_HFS : 0)", 0, 0, [("zlib", 400)])])
    m.add("one-zlib-block", "udif", image, disk)

    image = build(disk, [("One (Apple_HFS : 0)", 0, 0, [("raw", 400)])])
    m.add("one-raw-block", "udif", image, disk)

    # The sectors from 100 to 200 are in no block: they read as zeros.
    gap = bytearray(disk)
    gap[100 * 512:200 * 512] = bytes(100 * 512)
    gap = bytes(gap)
    image = build(gap, [("A (Apple_HFS : 0)", 0, 0, [("zlib", 100)]),
                        ("B (Apple_HFS : 1)", 1, 200, [("zlib", 200)])])
    m.add("gap", "udif", image, gap)

    # Many small blocks, so that the cache has to drop some.
    many = make_disk(2000, "many")
    image = build(many, [("M (Apple_HFS : 0)", 0, 0,
                          [("zlib", 4)] * 500)])
    m.add("many-blocks", "udif", image, many)

    # The tables in another order than the sectors.
    image = build(disk, [tables[1], tables[0], tables[3], tables[2],
                         tables[4]])
    m.add("tables-out-of-order", "udif", image, disk)

    # Broken images.
    good = build(disk, tables)
    m.add("no-koly", "udif", good[:-512] + bytes(512), None)
    m.add("too-short", "udif", good[:100], None)
    m.add("empty", "udif", b"", None)

    def tweak(offset, value, fmt):
        def inner(blkx):
            data = bytearray(blkx[0]["Data"])
            struct.pack_into(fmt, data, offset, value)
            return [dict(blkx[0], Data=bytes(data))] + blkx[1:]
        return inner

    one = [("X (Apple_HFS : 0)", 0, 0, [("zlib", 100), ("raw", 100)])]
    # The first block entry starts at 204: type, comment, sector, sectors,
    # offset, length.
    m.add("block-outside-fork", "udif",
          build(disk, one, extra=tweak(204 + 24, 1 << 40, ">Q")), None)
    m.add("block-offset-overflow", "udif",
          build(disk, one, extra=tweak(204 + 24, (1 << 64) - 10, ">Q")), None)
    m.add("block-length-overflow", "udif",
          build(disk, one, extra=tweak(204 + 32, (1 << 64) - 10, ">Q")), None)
    m.add("overlapping-blocks", "udif",
          build(disk, one, extra=tweak(204 + 40 + 8, 50, ">Q")), None)
    m.add("raw-too-short", "udif",
          build(disk, one, extra=tweak(204 + 40 + 32, 100, ">Q")), None)
    m.add("zlib-wrong-size", "udif",
          build(disk, one, extra=tweak(204 + 16, 99, ">Q")), None)
    m.add("zlib-block-too-large", "udif",
          build(disk, one, extra=tweak(204 + 16, 1 << 30, ">Q")), None)
    m.add("sectors-overflow", "udif",
          build(disk, one, extra=tweak(204 + 16, (1 << 64) - 1, ">Q")), None)
    m.add("table-count-too-large", "udif",
          build(disk, one, extra=tweak(200, 1 << 30, ">I")), None)
    m.add("bad-mish", "udif",
          build(disk, one, extra=tweak(0, 0x58585858, ">I")), None)
    m.add("mish-version-2", "udif",
          build(disk, one, extra=tweak(4, 2, ">I")), None)
    m.add("mish-version-0", "udif",
          build(disk, one, extra=tweak(4, 0, ">I")), None)
    # bzip2 blocks (libbz2 reads them): several streams, bytes after the last
    # stream, and the ways in which a block can be wrong.
    bz = [("X (Apple_HFS : 0)", 0, 0, [("bzip2x2", 100), ("bzip2tail", 100),
                                       ("bzip2", 200)])]
    m.add("bzip2-streams", "udif", build(disk, bz), disk)

    # ULMO: blocks that are xz streams (the ones that hdiutil writes have
    # the check CRC-64 or none; both are read).
    m.add("lzma-blocks", "udif", build(disk, [
        ("L (Apple_HFS : 0)", 0, 0, [("lzma", 100), ("zlib", 100),
                                     ("lzma", 150), ("raw", 50)])]), disk)
    m.add("lzma-one-block", "udif", build(disk, [
        ("L (Apple_HFS : 0)", 0, 0, [("lzma", 400)])]), disk)
    # ULFO: blocks of LZFSE data. Without the LZFSE library the image is
    # refused when it is opened.
    m.add("lzfse-blocks", "udif", build(disk, [
        ("L (Apple_HFS : 0)", 0, 0, [("lzfse", 100), ("zlib", 100),
                                     ("lzfse", 150), ("raw", 50)])]), disk)
    lf = [("X (Apple_HFS : 0)", 0, 0, [("lzfse", 100), ("raw", 100)])]
    lfsize = len(lzfse.encode(disk[:100 * 512]))
    m.add("lzfse-truncated", "udif",
          build(disk, lf, extra=tweak(204 + 32, lfsize - 10, ">Q")), None)
    m.add("lzfse-long-data", "udif",
          build(disk, lf, extra=tweak(204 + 16, 99, ">Q")), None)
    m.add("lzfse-short-data", "udif",
          build(disk, [lf[0][:3] + ([("lzfse", 100)],)],
                extra=tweak(204 + 16, 120, ">Q")), None)
    bad = bytearray(build(disk, lf))
    bad[0] ^= 0x10  # the magic of the first block
    m.add("lzfse-corrupt-data", "udif", bytes(bad), None)
    lz = [("X (Apple_HFS : 0)", 0, 0, [("lzma", 100), ("raw", 100)])]
    lzsize = len(lzma.compress(disk[:100 * 512]))
    for name, at in (("lzma-corrupt-data", lzsize // 2),
                     ("lzma-corrupt-header", 3),
                     ("lzma-corrupt-check", lzsize - 14)):
        bad = bytearray(build(disk, lz))
        bad[at] ^= 0x10
        m.add(name, "udif", bytes(bad), None)
    m.add("lzma-truncated", "udif",
          build(disk, lz, extra=tweak(204 + 32, lzsize - 10, ">Q")), None)
    m.add("lzma-long-data", "udif",
          build(disk, lz, extra=tweak(204 + 16, 99, ">Q")), None)
    m.add("lzma-short-data", "udif",
          build(disk, [lz[0][:3] + ([("lzma", 100)],)],
                extra=tweak(204 + 16, 120, ">Q")), None)
    m.add("lzma-empty-block", "udif",
          build(disk, lz, extra=tweak(204 + 32, 0, ">Q")), None)
    bz = [("X (Apple_HFS : 0)", 0, 0, [("bzip2", 100), ("raw", 100)])]
    size = len(bz2.compress(disk[:100 * 512]))
    for name, at in (("bzip2-corrupt-data", size // 2),
                     ("bzip2-corrupt-header", 5),
                     ("bzip2-corrupt-crc", size - 3)):
        bad = bytearray(build(disk, bz))
        bad[at] ^= 0x10
        m.add(name, "udif", bytes(bad), None)
    m.add("bzip2-truncated", "udif",
          build(disk, bz, extra=tweak(204 + 32, size - 10, ">Q")), None)
    m.add("bzip2-long-data", "udif",
          build(disk, bz, extra=tweak(204 + 16, 99, ">Q")), None)
    m.add("bzip2-short-data", "udif",
          build(disk, [bz[0][:3] + ([("bzip2", 100)],)],
                extra=tweak(204 + 16, 120, ">Q")), None)
    m.add("bzip2-block-too-large", "udif",
          build(disk, bz, extra=tweak(204 + 16, 1 << 30, ">Q")), None)
    m.add("bzip2-empty-block", "udif",
          build(disk, bz, extra=tweak(204 + 32, 0, ">Q")), None)

    xml = plistlib.dumps({"resource-fork": {"blkx": []}})
    m.add("no-tables", "udif", build(disk, one, xml_override=xml), None)
    m.add("not-a-plist", "udif", build(disk, one, xml_override=b"<xml"), None)
    m.add("no-xml", "udif", build(disk, one, xml_override=b""), None)

    m.close()

