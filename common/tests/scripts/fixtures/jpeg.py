# Test data for image/jpeg-info: JPEG files that are put together from their
# segments. The entropy coded data is made up, with stuffed bytes and restart
# markers; the reader does not decode it.
#
# The output of a case is one line, "<width> <height> <components>
# <progressive> <orientation> <Adobe transform> <trailing> <profile as hex>".
# The format field of a case that must fail is a part of the message.

import struct

from . import common

SOI = b"\xff\xd8"
EOI = b"\xff\xd9"
ENTROPY = b"\x12\xff\x00\x34\xff\xd0\x56\xff\xff\xd1\x78"


def segment(marker, body):
    return bytes([0xff, marker]) + struct.pack(">H", len(body) + 2) + body


def dqt(ids=(0,), precision=0, value=1):
    entry = struct.pack(">H" if precision else "B", value)
    return segment(0xdb, b"".join(bytes([precision << 4 | i]) + entry * 64
                                  for i in ids))


def dht(classes=((0, 0), (1, 0))):
    body = b""
    for kind, ident in classes:
        body += bytes([kind << 4 | ident]) + bytes([0, 2] + [0] * 14) + b"\0\1"
    return segment(0xc4, body)


def sof(marker, width, height, components, precision=8, sampling=0x11):
    body = struct.pack(">BHHB", precision, height, width, components)
    for i in range(components):
        body += bytes([i + 1, sampling, 0])
    return segment(marker, body)


def sos(ids, start=0, end=63, high=0, tables=0, entropy=ENTROPY, low=0):
    body = bytes([len(ids)])
    for i in ids:
        body += bytes([i, tables])
    return segment(0xda, body + bytes([start, end, high << 4 | low])) + entropy


def exif(orientation, order="MM", kind=3, count=1, entries=1, offset=8,
         end=4):
    e = ">" if order == "MM" else "<"
    tiff = order.encode() + struct.pack(e + "HIH", 42, offset, entries)
    tiff += struct.pack(e + "HHIHH", 0x112, kind, count, orientation,
                        0) * entries
    return segment(0xe1, b"Exif\0\0" + tiff + bytes(end))


def icc(number, count, data):
    return segment(0xe2, b"ICC_PROFILE\0" + bytes([number, count]) + data)


def output(width, height, components, progressive=0, orientation=1,
           transform=-1, trailing=0, profile=b""):
    return ("%d %d %d %d %d %d %d %s\n" % (
        width, height, components, progressive, orientation, transform,
        trailing, profile.hex())).encode()


def write(directory):
    m = common.Manifest(directory)

    def baseline(components=3, *extra):
        return (SOI + b"".join(extra) + dqt() +
                sof(0xc0, 40, 30, components) + dht() +
                sos(range(1, components + 1)))

    m.add("baseline", "jpeg", baseline() + EOI, output(40, 30, 3))
    m.add("gray", "jpeg", baseline(1) + EOI, output(40, 30, 1))
    m.add("trailing", "jpeg", baseline() + EOI + b"abc",
          output(40, 30, 3, trailing=3))
    m.add("fill-bytes", "jpeg", baseline() + b"\xff\xff" + EOI,
          output(40, 30, 3))
    m.add("extended-16-bit-tables", "jpeg",
          SOI + dqt(precision=1) + sof(0xc1, 9, 7, 3) + dht() +
          sos((1, 2, 3)) + EOI, output(9, 7, 3))
    m.add("progressive", "jpeg",
          SOI + dqt() + sof(0xc2, 8, 8, 3) + dht(((0, 0),)) +
          sos((1, 2, 3), 0, 0) + dht(((1, 0),)) + sos((1,), 1, 5) +
          sos((1,), 6, 63, low=1) + sos((1,), 6, 63, 1) +
          sos((1, 2, 3), 0, 0, 1) + EOI,
          output(8, 8, 3, progressive=1))
    exif_mm = baseline(3, exif(6)) + EOI
    m.add("exif-big", "jpeg", exif_mm, output(40, 30, 3, orientation=6))
    m.add("exif-little", "jpeg", baseline(3, exif(3, "II")) + EOI,
          output(40, 30, 3, orientation=3))
    m.add("profile", "jpeg",
          baseline(3, icc(2, 2, b"world"), icc(1, 2, b"hello ")) + EOI,
          output(40, 30, 3, profile=b"hello world"))
    m.add("adobe-ycck", "jpeg",
          baseline(4, segment(0xee, b"Adobe\0\x64" + bytes(4) + b"\2")) + EOI,
          output(40, 30, 4, transform=2))
    m.add("separate-scans", "jpeg",
          SOI + dqt() + sof(0xc0, 8, 8, 3) + dht() + sos((2,)) + sos((3,)) +
          sos((1,)) + EOI, output(8, 8, 3))
    m.add("comment-and-restart", "jpeg",
          baseline(3, segment(0xfe, b"hi"), segment(0xdd, b"\0\4")) + EOI,
          output(40, 30, 3))

    def bad(name, message, data):
        m.add(name, message, data, None)

    head = SOI + dqt() + sof(0xc0, 40, 30, 3) + dht()
    def scans(name, message, *parts):
        bad(name, message, head + b"".join(parts) + EOI)

    scans("component-missing", "component without a scan", sos((1,)))
    scans("component-twice", "names a component twice", sos((1, 1, 1)))
    scans("component-again", "two scans of one component", sos((1, 2)),
          sos((1, 3)))
    scans("sequential-high", "invalid scan", sos((1, 2, 3), high=1))
    scans("sequential-low", "invalid scan", sos((1, 2, 3), low=1))
    scans("scan-empty", "scan without image data",
          sos((1, 2, 3), entropy=b""))
    scans("scan-only-restarts", "scan without image data",
          sos((1, 2, 3), entropy=b"\xff\xd0\xff\xff\xd1"))
    progressive = SOI + dqt() + sof(0xc2, 8, 8, 3) + dht()

    def refined(name, message, *parts):
        bad(name, message, progressive + b"".join(parts) + EOI)

    refined("no-dc", "component without a scan", sos((1, 2), 0, 0))
    refined("only-refinement", "component without a scan",
            sos((1, 2, 3), 0, 0, 1))
    refined("approximation-high", "invalid scan",
            sos((1, 2, 3), 0, 0, low=14))
    refined("approximation-step", "invalid scan",
            sos((1, 2, 3), 0, 0, 3, low=1))
    bad("dqt-zero", "value of 0", SOI + dqt(value=0) + EOI)
    bad("dqt-zero-wide", "value of 0",
        SOI + dqt(precision=1, value=0) + EOI)
    bad("baseline-wide", "16-bit quantization",
        SOI + dqt(precision=1) + sof(0xc0, 4, 4, 3) + dht() +
        sos((1, 2, 3)) + EOI)
    bad("dht-full", "Huffman table",
        SOI + segment(0xc4, bytes([0, 2] + [0] * 15) + bytes(2)) + EOI)
    bad("dht-empty", "missing Huffman",
        SOI + dqt() + sof(0xc0, 4, 4, 3) + dht() +
        segment(0xc4, bytes(17)) + sos((1, 2, 3)) + EOI)

    def wrong_exif(name, *segments):
        bad(name, "damaged Exif", baseline(3, *segments) + EOI)

    wrong_exif("exif-type", exif(6, kind=4))
    wrong_exif("exif-count", exif(6, count=2))
    wrong_exif("exif-zero", exif(0))
    wrong_exif("exif-nine", exif(9))
    wrong_exif("exif-twice", exif(6, entries=2))
    wrong_exif("exif-no-next", exif(6, end=3))
    wrong_exif("exif-offset", exif(6, offset=4))
    bad("exif-second", "second Exif",
        baseline(3, exif(6), segment(0xe1, b"Exif\0\0MM\0*\0\0\0\x08" +
                                     bytes(6))) + EOI)
    bad("empty", "not a JPEG", b"")
    bad("signature", "not a JPEG", b"\xff\xd9" + baseline()[2:])
    bad("only-soi", "cut off before the end", SOI)
    bad("no-eoi", "cut off in the image data", baseline())
    bad("cut-entropy", "cut off in the image data", baseline()[:-3])
    bad("cut-marker", "cut off in the image data", baseline() + b"\xff")
    bad("cut-segment", "longer than the file", head[:30])
    bad("short-length", "too short", SOI + b"\xff\xfe\0\1" + EOI)
    bad("garbage", "bytes between", SOI + b"\0" + EOI)
    bad("no-scan", "no image data", head + EOI)
    bad("restart", "unexpected marker", SOI + b"\xff\xd0" + EOI)
    bad("frames", "second frame",
        head + sof(0xc0, 40, 30, 3) + sos((1, 2, 3)) + EOI)
    bad("scan-first", "scan before the frame",
        SOI + dqt() + dht() + sos((1,)) + EOI)

    def frame(name, message, data):
        bad(name, message, SOI + dqt() + data + dht() + sos((1, 2, 3)) + EOI)

    frame("precision", "precision of 12", sof(0xc1, 4, 4, 3, precision=12))
    frame("two-components", "number of components 2", sof(0xc0, 4, 4, 2))
    frame("width", "empty or too large", sof(0xc0, 0, 4, 3))
    frame("height", "empty or too large", sof(0xc0, 4, 0, 3))
    frame("large", "empty or too large", sof(0xc0, 65535, 65535, 3))
    frame("sampling", "invalid component", sof(0xc0, 4, 4, 3, sampling=0x51))
    frame("frame-length", "wrong length",
          segment(0xc0, struct.pack(">BHHB", 8, 4, 4, 3)))
    frame("lossless", "unsupported JPEG coding", sof(0xc3, 4, 4, 3))
    frame("arithmetic", "unsupported JPEG coding", sof(0xc9, 4, 4, 3))
    bad("dnl", "unsupported marker 220",
        SOI + segment(0xdc, b"\0\4") + EOI)
    bad("dqt", "quantization table", SOI + segment(0xdb, b"\0\1") + EOI)
    bad("dqt-empty", "quantization table", SOI + segment(0xdb, b"") + EOI)
    bad("dht", "Huffman table", SOI + segment(0xc4, bytes(5)) + EOI)
    bad("dht-codes", "Huffman table",
        SOI + segment(0xc4, bytes([0, 3] + [0] * 15) + bytes(3)) + EOI)
    bad("dht-values", "Huffman table",
        SOI + segment(0xc4, bytes([0, 0, 3] + [0] * 14) + bytes(1)) + EOI)
    bad("no-quantization", "missing quantization",
        SOI + sof(0xc0, 4, 4, 3) + dht() + sos((1, 2, 3)) + EOI)
    bad("no-huffman", "missing Huffman",
        SOI + dqt() + sof(0xc0, 4, 4, 3) + sos((1, 2, 3)) + EOI)
    bad("scan-component", "unknown component", head + sos((9,)) + EOI)
    bad("scan-spectral", "invalid scan", head + sos((1,), 1, 63) + EOI)
    bad("scan-length", "invalid scan",
        head + segment(0xda, b"\1\1\0\0") + EOI)
    bad("restart-length", "restart interval",
        SOI + segment(0xdd, b"\0") + EOI)
    bad("exif", "damaged Exif",
        baseline(3, segment(0xe1, b"Exif\0\0junk")) + EOI)
    bad("profile-number", "invalid profile",
        baseline(3, icc(3, 2, b"x")) + EOI)
    bad("profile-count", "invalid profile",
        baseline(3, icc(1, 2, b"x"), icc(2, 3, b"y")) + EOI)
    bad("profile-repeated", "repeated profile",
        baseline(3, icc(1, 2, b"x"), icc(1, 2, b"y")) + EOI)
    bad("profile-missing", "missing profile",
        baseline(3, icc(1, 2, b"x")) + EOI)
    m.close()
