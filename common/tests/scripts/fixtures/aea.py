# Test data for archive/aea: AEA files of profile 0 that a small writer here
# makes in the layout of Xcode_27.3.aea (see FINDINGS-AEA.md), and damaged
# ones. The expected result is a listing that a second, separate reader in
# this file makes from the bytes (parse() below, which also lists the real
# Xcode_27.3.aea: tests/scripts/aea-list.py). The writer's own bookkeeping
# must agree with it:
#
#   info TAB <payload size> TAB <container size> TAB <segment size> TAB
#       <segments per cluster>
#   <offset> TAB <stored size> TAB <size> TAB <start> TAB <raw 0/1> TAB
#       <sha256 in hex> TAB <result>
#
# 'result' is "ok" (the segment decodes to <name>.data at <start>), "fail"
# (decoding must fail) or "sum" (it decodes, but the checksum is wrong).

import hashlib
import lzma
import os
import struct
import zlib

from . import common, lzfse

SIGNATURE_SIZE = 128
UNUSED_SIZE = 96
SLOT = 40


def pem_entry(size):
    """One auth data entry: u32 size, key, NUL, value."""
    key = b"com.apple.ias.signature.certificate-chain\0"
    value = (b"-----BEGIN CERTIFICATE-----\n" +
             common.random_bytes("pem%d" % size, size) +
             b"\n-----END CERTIFICATE-----")
    return struct.pack("<I", 4 + len(key) + len(value)) + key + value


def parse(data):
    """Reads an AEA file of profile 0. Returns (info, segments), segments
    being dicts. Raises ValueError if the file is not valid."""
    if data[:4] != b"AEA1":
        raise ValueError("magic")
    profile = int.from_bytes(data[4:7], "little")
    if profile != 0:
        raise ValueError("profile")
    auth = struct.unpack_from("<I", data, 8)[0]
    root = 12 + auth + SIGNATURE_SIZE + UNUSED_SIZE
    if len(data) < root + 80:
        raise ValueError("short")
    payload, container, seg_size, per = struct.unpack_from("<QQII", data, root)
    comp, check = data[root + 24], data[root + 25]
    if comp not in b"xz" or check != 2:
        raise ValueError("algorithms")
    if not (0 < seg_size <= 1 << 30 and 0 < per <= 1 << 16):
        raise ValueError("sizes")
    if container > len(data):
        raise ValueError("cut off")
    count = -(-payload // seg_size)
    pos = root + 80
    segments = []
    start = 0
    left = count
    while left:
        used = min(left, per)
        table = data[pos:pos + per * SLOT]
        if len(table) < per * SLOT:
            raise ValueError("table")
        at = pos + per * SLOT + (per + 1) * 32
        for i in range(per):
            size, stored = struct.unpack_from("<II", table, i * SLOT)
            if i >= used:
                if size or stored:
                    raise ValueError("unused slot")
                continue
            index = count - left + i
            want = payload - index * seg_size if index == count - 1 \
                else seg_size
            if size != want or not stored or at + stored > container:
                raise ValueError("segment %d" % index)
            segments.append({"compression": comp, "offset": at, "stored": stored, "size": size,
                             "start": start, "raw": stored == size,
                             "sha": table[i * SLOT + 8:(i + 1) * SLOT]})
            at += stored
            start += size
        pos = at
        left -= used
    if pos != container:
        raise ValueError("end")
    info = {"payload": payload, "container": container, "segment": seg_size,
            "per": per}
    return info, segments


def decode(data, segment, check=True):
    """The decoded bytes of a segment, or None if they are not right."""
    stored = data[segment["offset"]:segment["offset"] + segment["stored"]]
    try:
        if segment["raw"]:
            plain = stored
        elif segment["compression"] == ord("z"):
            plain = zlib.decompress(stored)
        else:
            # Python's lzma.decompress() ignores bytes after the stream,
            # the reader does not, so it is used here.
            decoder = lzma.LZMADecompressor(format=lzma.FORMAT_XZ)
            plain = decoder.decompress(stored)
            if not decoder.eof or decoder.unused_data.strip(b"\0"):
                return None
    except (lzma.LZMAError, zlib.error):
        return None
    if len(plain) != segment["size"]:
        return None
    if check and hashlib.sha256(plain).digest() != segment["sha"]:
        return None
    return plain


def listing(data, payload):
    """The expected text of a file that parse() accepts."""
    info, segments = parse(data)
    lines = ["info\t%d\t%d\t%d\t%d" % (info["payload"], info["container"],
                                       info["segment"], info["per"])]
    for s in segments:
        plain = decode(data, s, check=False)
        if plain is None:
            result = "fail"
        elif hashlib.sha256(plain).digest() != s["sha"]:
            result = "sum"
        else:
            assert plain == payload[s["start"]:s["start"] + s["size"]]
            result = "ok"
        lines.append("%d\t%d\t%d\t%d\t%d\t%s\t%s" % (
            s["offset"], s["stored"], s["size"], s["start"],
            1 if s["raw"] else 0, s["sha"].hex(), result))
    return ("\n".join(lines) + "\n").encode("utf-8")


def segment_bytes(part, raw=None, check=lzma.CHECK_NONE):
    """(stored bytes, raw) of one segment: raw if xz does not make it
    smaller, as the Xcode files are made."""
    packed = lzma.compress(part, format=lzma.FORMAT_XZ, check=check)
    is_raw = len(packed) >= len(part) if raw is None else raw
    return (part if is_raw else packed), is_raw


def build(payload, seg_size, per, raw=None, check=lzma.CHECK_NONE,
          auth=1000, profile=0, strength=0, tail=b"", lie=None,
          compression="xz"):
    """An AEA file. 'lie' is a function that may change the segments
    (stored bytes, sha256 of the plain bytes) before they are written.
    'compression' is "xz", "zlib" or "lzfse" (the segments are then LZFSE buffers
    of stored and LZVN blocks, see lzfse.py)."""
    segs = []
    for start in range(0, len(payload), seg_size):
        part = payload[start:start + seg_size]
        if compression in ("lzfse", "zlib"):
            packed = lzfse.encode(part) if compression == "lzfse" else \
                zlib.compress(part)
            stored = part if raw or (raw is None and
                                     len(packed) >= len(part)) else packed
        else:
            stored, _ = segment_bytes(part, raw, check)
        segs.append([stored, hashlib.sha256(part).digest(), len(part)])
    if lie:
        lie(segs)
    auth_data = pem_entry(auth) if auth else b""
    head = b"AEA1" + profile.to_bytes(3, "little") + bytes([strength]) + \
        struct.pack("<I", len(auth_data)) + auth_data
    sig = b"\x30\x46\x02\x21" + common.random_bytes("sig", 70)
    head += sig + bytes(SIGNATURE_SIZE - len(sig))
    head += common.random_bytes("unused", UNUSED_SIZE)
    body = b""
    for first in range(0, len(segs), per):
        group = segs[first:first + per]
        table = b""
        for stored, sha, size in group:
            table += struct.pack("<II", size, len(stored)) + sha
        table += bytes(SLOT) * (per - len(group))
        macs = common.random_bytes("mac%d" % first, (per + 1) * 32)
        body += table + macs + b"".join(s[0] for s in group)
    container = len(head) + 80 + len(body)
    root = struct.pack("<QQII", len(payload), container, seg_size, per) + \
        bytes([{"xz": 120, "lzfse": 101, "zlib": 122}[compression], 2]) + bytes(22)
    return head + root + common.random_bytes("rootmac", 32) + body + tail


def add(m, name, data, payload):
    with open(os.path.join(m.directory, name + ".data"), "wb") as f:
        f.write(payload)
    m.add(name, "aea", data, listing(data, payload))


def good(m, name, payload, seg_size, per, **kw):
    add(m, name, build(payload, seg_size, per, **kw), payload)


def write(directory):
    m = common.Manifest(directory)
    text = common.text_bytes("aea", 300000)
    noise = common.random_bytes("aea", 200000)
    good(m, "one-segment", text[:1000], 4096, 256)
    good(m, "exact-multiple", text[:4096 * 3], 4096, 2)
    good(m, "one-byte-tail", text[:4096 * 2 + 1], 4096, 256)
    good(m, "full-last-cluster", text[:30000], 5000, 3)
    good(m, "partial-last-cluster", text[:30000], 5000, 4)
    good(m, "one-segment-per-cluster", text[:20000], 5000, 1)
    good(m, "mixed", text[:70000] + noise[:70000] + text[:70000] +
         noise[:100000], 65536, 2)
    good(m, "random-raw", noise, 65536, 256)
    good(m, "all-xz-even-if-bigger", noise[:30000], 10000, 4, raw=False)
    good(m, "all-raw-even-if-small", text[:30000], 10000, 4, raw=True)
    good(m, "tiny-segments", text[:60], 1, 7)
    good(m, "empty-payload", b"", 4096, 256)
    good(m, "no-auth-data", text[:9000], 4096, 256, auth=0)
    good(m, "large-auth-data", text[:9000], 4096, 256, auth=200000)
    good(m, "scrypt-strength", text[:9000], 4096, 256, strength=7)
    good(m, "xz-with-crc64", text[:30000], 10000, 256, check=lzma.CHECK_CRC64)
    good(m, "sixteen-mib-segments", text[:200000] * 90, 16 << 20, 256)
    good(m, "bytes-after-the-file", text[:9000], 4096, 256,
         tail=b"more bytes after the container")

    payload = text[:40000]
    ok = build(payload, 10000, 256)
    info, segs = parse(ok)

    # Listing works, decoding does not.
    def corrupt(s):
        broken = bytearray(s[1][0])
        broken[len(broken) // 2] ^= 0xff
        s[1][0] = bytes(broken)

    def wrong_sum(s):
        s[2][1] = bytes(32)

    def short(s):
        s[0][0] = lzma.compress(payload[:9990], format=lzma.FORMAT_XZ,
                                check=lzma.CHECK_NONE)

    def long(s):
        s[0][0] = lzma.compress(payload[:10010], format=lzma.FORMAT_XZ,
                                check=lzma.CHECK_NONE)

    def trailing(s):
        s[3][0] = s[3][0] + b"\0\0\0\0x"

    for name, lie in (("corrupt-xz", corrupt), ("wrong-checksum", wrong_sum),
                      ("decodes-short", short), ("decodes-long", long),
                      ("junk-after-xz", trailing)):
        add(m, name, build(payload, 10000, 256, lie=lie), payload)

    good(m, "zlib-mixed", text[:10000] + noise[:10000], 10000, 4,
         compression="zlib")

    def adler(s):
        packed = s[0][0]
        s[0][0] = packed[:-1] + bytes([packed[-1] ^ 1])

    def cut_zlib(s):
        s[0][0] = s[0][0][:-4]

    def long_zlib(s):
        s[0][0] = zlib.compress(payload[:10001])

    for name, lie in (("adler", adler), ("cut", cut_zlib),
                      ("long", long_zlib), ("sha", wrong_sum)):
        good(m, "zlib-" + name, payload, 10000, 4, compression="zlib",
             lie=lie)

    auth_len = struct.unpack_from("<I", ok, 8)[0]
    root = 12 + auth_len + SIGNATURE_SIZE + UNUSED_SIZE

    def patched(offset, value, size):
        data = bytearray(ok)
        data[offset:offset + size] = value
        return bytes(data)

    first = root + 80
    slot = lambda i: first + i * SLOT
    bad = {
        "empty": b"",
        "short": ok[:11],
        "bad-magic": b"AEA2" + ok[4:],
        "profile-1": patched(4, b"\x01", 1),
        "profile-high-byte": patched(6, b"\x01", 1),
        "profile-2-encrypted": patched(4, b"\x02", 1),
        "auth-data-too-large": patched(8, struct.pack("<I", (1 << 20) + 1),
                                       4),
        "auth-data-beyond-file": patched(8, struct.pack("<I", 1 << 19), 4),
        "headers-cut": ok[:root + 40],
        "compression-lz4": patched(root + 24, b"4", 1),
        "compression-lzbitmap": patched(root + 24, b"b", 1),
        "compression-none": patched(root + 24, b"\0", 1),
        "checksum-none": patched(root + 25, b"\0", 1),
        "checksum-1": patched(root + 25, b"\x01", 1),
        "segment-size-zero": patched(root + 16, bytes(4), 4),
        "segment-size-too-large": patched(
            root + 16, struct.pack("<I", (1 << 30) + 1), 4),
        "per-cluster-zero": patched(root + 20, bytes(4), 4),
        "per-cluster-too-large": patched(
            root + 20, struct.pack("<I", (1 << 16) + 1), 4),
        "container-too-small": patched(root + 8, struct.pack("<Q", 100), 8),
        "container-larger-than-file": patched(
            root + 8, struct.pack("<Q", len(ok) + 1), 8),
        "container-smaller-than-data": patched(
            root + 8, struct.pack("<Q", len(ok) - 1), 8),
        "payload-too-small": patched(root, struct.pack("<Q", 39000), 8),
        "payload-too-large": patched(root, struct.pack("<Q", 40001), 8),
        "payload-huge": patched(root, struct.pack("<Q", 1 << 62), 8),
        "first-slot-size": patched(slot(0), struct.pack("<I", 9999), 4),
        "last-slot-size": patched(slot(3), struct.pack("<I", 9999), 4),
        "slot-stored-one-too-many": patched(
            slot(3) + 4, struct.pack(
                "<I", struct.unpack_from("<I", ok, slot(3) + 4)[0] + 1), 4),
        "slot-stored-zero": patched(slot(1) + 4, bytes(4), 4),
        "slot-stored-too-large": patched(
            slot(1) + 4, struct.pack("<I", 0xffffffff), 4),
        "slot-stored-too-small": patched(
            slot(1) + 4, struct.pack("<I", 5), 4),
        "unused-slot-size": patched(slot(4), struct.pack("<I", 1), 4),
        "unused-slot-stored": patched(slot(100) + 4, struct.pack("<I", 1), 4),
        "unused-slot-checksum": patched(slot(4) + 39, b"\x01", 1),
        "table-cut": ok[:first + 100],
        "data-cut": ok[:-1],
        "stream-cut-in-data": ok[:len(ok) // 2],
    }
    # A container that claims to be larger than its data.
    bad["container-larger-and-padded"] = patched(
        root + 8, struct.pack("<Q", len(ok) + 10), 8) + bytes(10)
    for name, data in bad.items():
        m.add("invalid-" + name, "aea", data, None)

    # LZFSE segments: the listing is the same as for xz (parse() reads the
    # algorithm byte as xz or zlib, so these files have no listing text; the
    # test reads them with the payload that is saved next to them).
    lz = common.Manifest(os.path.join(os.path.dirname(directory), "aealzfse"))
    for name, data, size, per, kw in (
            ("text", text[:50000], 10000, 4, {}),
            ("mixed", text[:30000] + noise[:30000] + text[:30000], 20000, 2,
             {}),
            ("one-byte", b"x", 4096, 256, {}),
            ("raw", noise[:20000], 5000, 256, {"raw": True}),
            ("empty", b"", 4096, 256, {})):
        lz.add(name, "aea", build(data, size, per, compression="lzfse", **kw),
               data)
    # A segment without its end block: LZFSE fails, the SHA-256 is not
    # reached.
    cut = build(text[:10000], 10000, 4, compression="lzfse")
    lz.add("cut-segment", "aea", cut[:-4] + bytes(4), None)
    lz.close()

    # Every prefix of a small file must fail.
    add(m, "small", build(text[:50], 20, 2, auth=10), text[:50])
    m.close()
