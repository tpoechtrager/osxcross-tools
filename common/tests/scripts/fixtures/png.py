# Test data for image/png: PNG files from an encoder of its own (struct and
# zlib), with every color type, depth, filter and interlacing, tRNS, the
# chunks about colors, CgBI, and damaged files.
#
# The expected output of a case is "<width> <height> <channels> <depth>\n" and
# the samples, 16-bit ones big-endian. The format field of a case that must
# fail is a part of the error message.

import random
import struct
import zlib

from . import common

SIGNATURE = b"\x89PNG\r\n\x1a\n"
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
DEPTHS = {0: (1, 2, 4, 8, 16), 2: (8, 16), 3: (1, 2, 4, 8), 4: (8, 16),
          6: (8, 16)}
# Adam7: x and y of the first pixel and the distances.
PASSES = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4),
          (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2))

# Exif data with the orientation 1.
UPRIGHT = b"MM\0*" + struct.pack(">IHHHIHHI", 8, 1, 0x112, 3, 1, 1, 0, 0)


def chunk(name, data, crc=None):
    if crc is None:
        crc = zlib.crc32(name + data) & 0xffffffff
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", crc)


def header(width, height, depth, color, interlace=0, method=(0, 0)):
    return chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, color,
                                      method[0], method[1], interlace))


def pack_row(samples, depth):
    if depth == 16:
        return b"".join(struct.pack(">H", v) for v in samples)
    if depth == 8:
        return bytes(samples)
    out = bytearray((len(samples) * depth + 7) // 8)
    for i, v in enumerate(samples):
        out[i * depth // 8] |= v << (8 - depth - i * depth % 8)
    return bytes(out)


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def filter_row(kind, row, previous, step):
    out = bytearray([kind])
    for i, value in enumerate(row):
        left = row[i - step] if i >= step else 0
        up = previous[i]
        corner = previous[i - step] if i >= step else 0
        out.append((value - (0, left, up, (left + up) // 2,
                             paeth(left, up, corner))[kind]) & 255)
    return bytes(out)


def scanlines(pixels, width, height, depth, color, interlace, filters):
    """pixels[y][x] is the list of the samples of a pixel."""
    bits = CHANNELS[color] * depth
    step = 1 if bits < 8 else bits // 8
    out = bytearray()
    count = 0
    for x0, y0, dx, dy in (PASSES if interlace else ((0, 0, 1, 1),)):
        xs = range(x0, width, dx)
        ys = range(y0, height, dy)
        if not len(xs) or not len(ys):
            continue
        previous = bytes((len(xs) * bits + 7) // 8)
        for y in ys:
            row = pack_row([v for x in xs for v in pixels[y][x]], depth)
            out += filter_row(filters[count % len(filters)], row, previous,
                              step)
            count += 1
            previous = row
    return bytes(out)


def expected(pixels, width, height, depth, color, palette, trns):
    channels = 2 if color in (0, 4) else 4
    out_depth = 16 if depth == 16 else 8
    top = (1 << out_depth) - 1
    scale = 255 // ((1 << depth) - 1) if depth < 8 else 1
    values = []
    for row in pixels:
        for pixel in row:
            if color == 3:
                i = pixel[0]
                alpha = trns[i] if trns is not None and i < len(trns) else 255
                values += list(palette[i]) + [alpha]
            elif color in (0, 2):
                key = trns is not None and list(pixel) == list(trns)
                values += [v * scale for v in pixel] + [0 if key else top]
            else:
                values += list(pixel)
    head = b"%d %d %d %d\n" % (width, height, channels, out_depth)
    if out_depth == 8:
        return head + bytes(values)
    return head + b"".join(struct.pack(">H", v) for v in values)


def build(seed, width, height, depth, color, interlace=0,
          filters=(0, 1, 2, 3, 4), transparency=False, split=1):
    rnd = random.Random(seed)
    palette = None
    top = (1 << depth) - 1
    if color == 3:
        palette = [tuple(rnd.randrange(256) for _ in range(3))
                   for _ in range(rnd.randint(1, 1 << depth))]
    pixels = [[[rnd.randrange(len(palette))] if color == 3 else
               [rnd.choice((0, top, rnd.randint(0, top)))
                for _ in range(CHANNELS[color])]
               for _ in range(width)] for _ in range(height)]
    trns = None
    trns_chunk = b""
    if transparency:
        if color == 3:
            trns = [rnd.choice((0, 1, 127, 128, 254, 255))
                    for _ in range(rnd.randint(1, len(palette)))]
            trns_chunk = chunk(b"tRNS", bytes(trns))
        else:
            trns = list(pixels[0][0])
            pixels[height // 2][width // 2] = list(trns)
            trns_chunk = chunk(b"tRNS", b"".join(struct.pack(">H", v)
                                                 for v in trns))
    data = zlib.compress(scanlines(pixels, width, height, depth, color,
                                   interlace, filters))
    size = max(1, len(data) // split)
    file = SIGNATURE + header(width, height, depth, color, interlace)
    if palette is not None:
        file += chunk(b"PLTE", bytes(v for entry in palette for v in entry))
    file += trns_chunk
    for i in range(0, len(data), size):
        file += chunk(b"IDAT", data[i:i + size])
    file += chunk(b"IEND", b"")
    return file, expected(pixels, width, height, depth, color, palette, trns)


def cgbi(width, height, color, seed):
    """Apple's variant: raw deflate, premultiplied BGRA."""
    rnd = random.Random(seed)
    channels = 3 if color == 2 else 4
    stored = []
    result = []
    for y in range(height):
        row = []
        for x in range(width):
            alpha = 255 if channels == 3 else rnd.choice(
                (0, 1, 127, 128, 254, 255, rnd.randrange(256)))
            pre = [rnd.randint(0, alpha) for _ in range(3)]
            row.append([pre[2], pre[1], pre[0]] + [alpha] * (channels - 3))
            result += [(v * 255 + alpha // 2) // alpha if alpha else 0
                       for v in pre] + [alpha]
        stored.append(row)
    compressor = zlib.compressobj(9, zlib.DEFLATED, -15)
    data = compressor.compress(scanlines(stored, width, height, 8, color, 0,
                                         (0, 1, 2, 3, 4)))
    data += compressor.flush()
    file = (SIGNATURE + chunk(b"CgBI", b"\x50\x00\x20\x02") +
            header(width, height, 8, color) + chunk(b"IDAT", data) +
            chunk(b"IEND", b""))
    head = b"%d %d 4 8\n" % (width, height)
    return file, head + bytes(result)


def write_errors(m):
    good, _ = build(1, 4, 3, 8, 6)
    ihdr = header(4, 3, 8, 6)
    rows = bytes(3 * (1 + 4 * 4))
    idat = chunk(b"IDAT", zlib.compress(rows))
    iend = chunk(b"IEND", b"")

    def png(*chunks):
        return SIGNATURE + b"".join(chunks)

    def add(name, message, data):
        m.add(name, message, data, None)

    def image(*before):
        return png(ihdr, *(before + (idat, iend)))

    add("signature", "not a PNG file", b"\x89PNG\r\n\x1a\r" + good[8:])
    add("empty", "not a PNG file", b"")
    add("only-signature", "cut off before the IEND", SIGNATURE)
    add("cut", "longer than the file", good[:-20])
    add("no-iend", "cut off before the IEND", good[:-12])
    add("trailing", "bytes after the IEND", good + b"\0")
    add("crc", "wrong checksum of the IDAT",
        png(ihdr, chunk(b"IDAT", zlib.compress(rows), 0), iend))
    add("crc-ancillary", "wrong checksum of the tEXt",
        image(chunk(b"tEXt", b"a\0b", 1)))
    add("type", "invalid chunk type", image(chunk(b"te1t", b"")))
    add("critical", "unknown critical chunk ABCD",
        image(chunk(b"ABCD", b"")))
    add("first", "the first chunk is not IHDR", png(idat, iend))
    add("two-headers", "second IHDR", image(ihdr))
    add("header-size", "IHDR has 12 bytes",
        png(chunk(b"IHDR", bytes(12)), iend))
    add("width-zero", "empty or too large", png(header(0, 3, 8, 6), iend))
    add("width-large", "empty or too large",
        png(header(32769, 1, 8, 6), iend))
    add("pixels-large", "empty or too large",
        png(header(32768, 32768, 8, 6), iend))
    add("deep-large", "empty or too large",
        png(header(8192, 8192, 16, 6), iend))
    add("depth", "cannot have depth 4", png(header(4, 3, 4, 6), iend))
    add("color-type", "unknown color type 5", png(header(4, 3, 8, 5), iend))
    add("compression", "unknown compression",
        png(header(4, 3, 8, 6, 0, (1, 0)), iend))
    add("filter-method", "unknown filter method",
        png(header(4, 3, 8, 6, 0, (0, 1)), iend))
    add("interlace-method", "unknown interlace",
        png(header(4, 3, 8, 6, 2), iend))
    add("no-idat", "no IDAT chunk", png(ihdr, iend))
    add("idat-apart", "not in a row",
        png(ihdr, idat, chunk(b"tEXt", b"a\0b"), idat, iend))
    add("iend-data", "IEND is not empty",
        png(ihdr, idat, chunk(b"IEND", b"\0")))
    add("short", "shorter than the image",
        png(ihdr, chunk(b"IDAT", zlib.compress(rows[:-1])), iend))
    add("long", "longer than the image",
        png(ihdr, chunk(b"IDAT", zlib.compress(rows + b"\0")), iend))
    add("after-stream", "bytes after the compressed",
        png(ihdr, chunk(b"IDAT", zlib.compress(rows) + b"\0"), iend))
    add("empty-idat-stream", "image data: unexpected end",
        png(ihdr, chunk(b"IDAT", b""), iend))
    add("adler", "checksum mismatch",
        png(ihdr, chunk(b"IDAT", zlib.compress(rows)[:-1] + b"\x55"), iend))
    add("filter-type", "unknown filter type 5",
        png(ihdr, chunk(b"IDAT", zlib.compress(b"\x05" + rows[1:])), iend))
    add("no-plte", "no PLTE before IDAT",
        png(header(4, 3, 8, 3), idat, iend))
    add("plte-gray", "PLTE in a gray image",
        png(header(4, 3, 8, 0), chunk(b"PLTE", bytes(3)), iend))
    add("plte-size", "PLTE has 4 bytes", image(chunk(b"PLTE", bytes(4))))
    add("plte-depth", "PLTE has 9 bytes",
        png(header(4, 3, 1, 3), chunk(b"PLTE", bytes(9)), iend))
    add("plte-twice", "repeated or out of order",
        image(chunk(b"PLTE", bytes(3)), chunk(b"PLTE", bytes(3))))
    add("index", "palette index 1 is out of range",
        png(header(4, 3, 8, 3), chunk(b"PLTE", bytes(3)),
            chunk(b"IDAT", zlib.compress(b"\0\1\0\0\0" * 3)), iend))
    add("trns-alpha", "tRNS in an image with alpha",
        image(chunk(b"tRNS", bytes(2))))
    add("trns-size", "tRNS has 4 bytes",
        png(header(4, 3, 8, 0), chunk(b"tRNS", bytes(4)), iend))
    add("trns-range", "out of range",
        png(header(4, 3, 4, 0), chunk(b"tRNS", b"\0\x10"), iend))
    add("trns-early", "tRNS before PLTE",
        png(header(4, 3, 8, 3), chunk(b"tRNS", b"\0"), iend))
    add("trns-long", "tRNS has 2 bytes",
        png(header(4, 3, 8, 3), chunk(b"PLTE", bytes(3)),
            chunk(b"tRNS", bytes(2)), iend))
    add("srgb-late", "sRGB after PLTE or IDAT",
        png(ihdr, idat, chunk(b"sRGB", b"\0"), iend))
    add("srgb-value", "invalid sRGB", image(chunk(b"sRGB", b"\4")))
    add("srgb-twice", "second sRGB",
        image(chunk(b"sRGB", b"\0"), chunk(b"sRGB", b"\0")))
    add("gama-zero", "invalid gAMA", image(chunk(b"gAMA", bytes(4))))
    add("chrm-size", "invalid cHRM", image(chunk(b"cHRM", bytes(31))))
    add("cicp-size", "invalid cICP", image(chunk(b"cICP", bytes(3))))
    add("iccp-name", "invalid iCCP", image(chunk(b"iCCP", b"x")))
    add("iccp-method", "invalid iCCP",
        image(chunk(b"iCCP", b"x\0\1" + zlib.compress(b"abc"))))
    add("iccp-after", "iCCP has bytes after",
        image(chunk(b"iCCP", b"x\0\0" + zlib.compress(b"abc") + b"\0")))
    add("iccp-empty", "iCCP has an empty",
        image(chunk(b"iCCP", b"x\0\0" + zlib.compress(b""))))
    add("iccp-bad", "iCCP: ", image(chunk(b"iCCP", b"x\0\0abcd")))
    add("iccp-huge", "iCCP: decompressed data is too large",
        image(chunk(b"iCCP", b"x\0\0" + zlib.compress(bytes(17 << 20)))))
    add("animated", "animated PNG", image(chunk(b"acTL", bytes(8))))
    add("ornt", "unsupported orNT orientation 6",
        image(chunk(b"orNT", b"\6")))
    exif = (b"MM\0*" + struct.pack(">IHHHIHHI", 8, 1, 0x112, 3, 1, 3, 0, 0))
    add("exif", "unsupported eXIf orientation 3",
        image(chunk(b"eXIf", exif)))
    add("exif-bad", "invalid eXIf",
        image(chunk(b"eXIf", b"MM\0*" + struct.pack(">IH", 8, 200))))
    add("chunk-length", "chunk length above",
        png(ihdr, struct.pack(">I", 0x80000000) + b"IDAT" + bytes(4)))
    add("reserved-bit", "reserved bit", image(chunk(b"teXt"[:2] + b"xt",
                                                    b"")))
    add("exif-twice", "second eXIf",
        image(chunk(b"eXIf", UPRIGHT), chunk(b"eXIf", UPRIGHT)))
    add("exif-late", "unsupported eXIf orientation 3",
        png(ihdr, idat, chunk(b"eXIf", exif), iend))
    # 68 bytes of rows allow 68 + 17 + 3 * 16 + 65536 bytes of IDAT.
    add("idat-large", "more compressed data",
        png(ihdr, chunk(b"IDAT", zlib.compress(rows) + bytes(40000)),
            chunk(b"IDAT", bytes(40000)), iend))
    compressor = zlib.compressobj(9, zlib.DEFLATED, -15)
    data = compressor.compress(b"\0\1\2\3") + compressor.flush()
    add("cgbi-trns", "CgBI image with a tRNS",
        png(chunk(b"CgBI", bytes(4)), header(1, 1, 8, 2),
            chunk(b"tRNS", bytes(6)), chunk(b"IDAT", data), iend))
    add("cgbi-depth", "unsupported CgBI",
        png(chunk(b"CgBI", bytes(4)), header(4, 3, 16, 6), iend))
    add("cgbi-gray", "unsupported CgBI",
        png(chunk(b"CgBI", bytes(4)), header(4, 3, 8, 0), iend))
    compressor = zlib.compressobj(9, zlib.DEFLATED, -15)
    data = compressor.compress(b"\0\2\0\0\1" + bytes(12)) + compressor.flush()
    add("cgbi-above", "color above its alpha",
        png(chunk(b"CgBI", bytes(4)), header(4, 1, 8, 6),
            chunk(b"IDAT", data), iend))


def write(directory):
    m = common.Manifest(directory)
    seed = 100
    for color, depths in sorted(DEPTHS.items()):
        for depth in depths:
            for interlace in (0, 1):
                for width, height in ((1, 1), (3, 5), (13, 11)):
                    seed += 1
                    file, out = build(seed, width, height, depth, color,
                                      interlace, split=1 + seed % 3)
                    m.add("c%d-d%d-i%d-%dx%d" % (color, depth, interlace,
                                                 width, height),
                          "png", file, out)
            if color in (0, 2, 3):
                seed += 1
                file, out = build(seed, 7, 6, depth, color, seed % 2,
                                  transparency=True)
                m.add("trns-c%d-d%d" % (color, depth), "png", file, out)
    for kind in range(5):
        file, out = build(seed + kind, 9, 9, 8, 6, filters=(kind,))
        m.add("filter%d" % kind, "png", file, out)
    # A flush after every row, the largest overhead of an encoder.
    compressor = zlib.compressobj(9)
    data = b""
    for i in range(3000):
        data += compressor.compress(bytes([0, i & 255]))
        data += compressor.flush(zlib.Z_FULL_FLUSH)
    data += compressor.flush()
    m.add("flushed-rows", "png",
          SIGNATURE + header(1, 3000, 8, 0) + chunk(b"IDAT", data) +
          chunk(b"IEND", b""),
          b"1 3000 2 8\n" + bytes(v for i in range(3000)
                                  for v in (i & 255, 255)))
    file, out = build(seed + 5, 5, 4, 8, 6)
    end = chunk(b"IEND", b"")
    assert file.endswith(end)
    m.add("exif-after-data", "png",
          file[:-len(end)] + chunk(b"eXIf", UPRIGHT) + end, out)
    for color in (2, 6):
        file, out = cgbi(9, 7, color, color)
        m.add("cgbi-c%d" % color, "png", file, out)
    write_errors(m)
    m.close()
