# Test data for image/color-profile: 16-bit PNGs with an ICC profile or the
# chunks about colors, and the sRGB values that the colors become.
#
# The expected values are computed here from the chromaticities and the curves,
# with sRGB and the source space both adapted to D50 with the Bradford
# transform. The profiles have the numbers as 16.16 fixed point.
#
# The output of a case is "<kind> <output> <converted>\n" (the numbers of
# ColorKind and ColorOutput) and the 16-bit samples, big-endian, alpha
# included. The format field of a case that must fail is a part of the message.

import random
import struct
import zlib

from . import common, png

D65 = (0.3127, 0.3290)
D50 = (0.96422, 1.0, 0.82521)
SRGB = ((0.64, 0.33), (0.30, 0.60), (0.15, 0.06))
P3 = ((0.68, 0.32), (0.265, 0.69), (0.15, 0.06))
ADOBE = ((0.64, 0.33), (0.21, 0.71), (0.15, 0.06))
GENERIC = ((0.625, 0.34), (0.28, 0.595), (0.155, 0.07))
BRADFORD = ((0.8951, 0.2664, -0.1614), (-0.7502, 1.7135, 0.0367),
            (0.0389, -0.0685, 1.0296))
KIND_SRGB, KIND_P3, KIND_GRAY, KIND_OTHER = 0, 1, 2, 3
OUT_SRGB, OUT_P3, OUT_GRAY = 0, 1, 2


def mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(len(b)))
             for j in range(len(b[0]))] for i in range(len(a))]


def apply(m, v):
    return [sum(m[i][k] * v[k] for k in range(3)) for i in range(3)]


def inverse(m):
    rows = [list(m[i]) + [float(i == j) for j in range(3)] for i in range(3)]
    for c in range(3):
        pivot = max(range(c, 3), key=lambda r: abs(rows[r][c]))
        rows[c], rows[pivot] = rows[pivot], rows[c]
        rows[c] = [v / rows[c][c] for v in rows[c]]
        for r in range(3):
            if r != c:
                rows[r] = [a - rows[r][c] * b for a, b in zip(rows[r], rows[c])]
    return [row[3:] for row in rows]


def matrix(primaries, white=D65):
    """The colorants of the primaries, adapted to D50, as columns."""
    def xyz(p):
        return [p[0] / p[1], 1.0, (1 - p[0] - p[1]) / p[1]]
    columns = [list(row) for row in zip(*[xyz(p) for p in primaries])]
    w = xyz(white)
    scale = apply(inverse(columns), w)
    rgb = [[columns[i][j] * scale[j] for j in range(3)] for i in range(3)]
    source, destination = apply(BRADFORD, w), apply(BRADFORD, D50)
    gain = [[destination[i] / source[i] if i == j else 0 for j in range(3)]
            for i in range(3)]
    return mul(mul(inverse(BRADFORD), mul(gain, BRADFORD)), rgb)


def srgb_linear(v):
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def srgb_encode(v):
    return v * 12.92 if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055


def clip(v):
    return min(max(v, 0.0), 1.0)


def fixed(v):
    return struct.pack(">i", int(round(v * 65536)))


def xyz_tag(column):
    return b"XYZ " + bytes(4) + b"".join(fixed(v) for v in column)


def curve_gamma(gamma):
    return b"curv" + bytes(4) + struct.pack(">IH", 1, int(round(gamma * 256)))


def curve_table(function, size=1024):
    return (b"curv" + bytes(4) + struct.pack(">I", size) +
            b"".join(struct.pack(">H", int(round(function(i / (size - 1)) *
                                                 65535)))
                     for i in range(size)))


def curve_parametric(function, parameters):
    return (b"para" + bytes(4) + struct.pack(">HH", function, 0) +
            b"".join(fixed(v) for v in parameters))


SRGB_PARAMETERS = (2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045)


def text_tag(text):
    encoded = text.encode("utf-16-be")
    return (b"mluc" + bytes(4) + struct.pack(">II", 1, 12) + b"enUS" +
            struct.pack(">II", len(encoded), 28) + encoded)


REQUIRED = ((b"desc", text_tag("test")), (b"cprt", text_tag("none")),
            (b"wtpt", xyz_tag(D50)))


def profile(tags, space=b"RGB ", pcs=b"XYZ ", required=REQUIRED, version=4,
            kind=b"mntr"):
    """Tags with the same data share it, as in real profiles."""
    tags = list(required) + list(tags)
    offset = 132 + 12 * len(tags)
    table = b""
    body = b""
    placed = {}
    for name, data in tags:
        if data not in placed:
            placed[data] = offset + len(body)
            body += data + bytes(-len(data) % 4)
        table += name + struct.pack(">II", placed[data], len(data))
    size = offset + len(body)
    head = bytearray(128)
    head[0:4] = struct.pack(">I", size)
    head[8] = version
    head[12:16] = kind
    head[16:20] = space
    head[20:24] = pcs
    head[36:40] = b"acsp"
    head[68:80] = b"".join(fixed(v) for v in D50)
    return bytes(head) + struct.pack(">I", len(tags)) + table + body


def rgb_profile(primaries, curve, extra=(), **options):
    columns = list(zip(*matrix(primaries)))
    tags = [(n, xyz_tag(c)) for n, c in zip((b"rXYZ", b"gXYZ", b"bXYZ"),
                                            columns)]
    tags += [(n, curve) for n in (b"rTRC", b"gTRC", b"bTRC")]
    return profile(tags + list(extra), **options)


def make_png(color, samples, chunks):
    width = len(samples)
    rows = png.scanlines([samples], width, 1, 16, color, 0, (0,))
    return (png.SIGNATURE + png.header(width, 1, 16, color) + b"".join(chunks) +
            png.chunk(b"IDAT", zlib.compress(rows)) +
            png.chunk(b"IEND", b""))


def iccp(data):
    return png.chunk(b"iCCP", b"p\0\0" + zlib.compress(data))


def gama(value):
    return png.chunk(b"gAMA", struct.pack(">I", value))


def chrm(primaries, white=D65):
    return png.chunk(b"cHRM", b"".join(
        struct.pack(">II", int(round(x * 1e5)), int(round(y * 1e5)))
        for x, y in (white,) + tuple(primaries)))


def pixels(seed, channels):
    rnd = random.Random(seed)
    fixed_values = [[0] * (channels - 1) + [65535],
                    [65535] * channels,
                    [32768] * (channels - 1) + [1]]
    if channels == 4:
        fixed_values += [[65535, 0, 0, 40000], [0, 65535, 0, 0],
                         [0, 0, 65535, 65535], [300, 20000, 64000, 65535]]
    return fixed_values + [[rnd.randrange(65536) for _ in range(channels)]
                           for _ in range(60)]


def expected(samples, kind, output, converted, source=None, curve=None):
    out = bytearray(b"%d %d %d\n" % (kind, output, converted))
    target = inverse(matrix(SRGB))
    for pixel in samples:
        color = [v / 65535 for v in pixel[:-1]]
        if not converted:
            values = color
        elif len(color) == 1:
            values = [curve(color[0]) ** (1 / 2.2)]
        else:
            linear = [curve(v) for v in color]
            values = [srgb_encode(clip(v))
                      for v in apply(target, apply(source, linear))]
        for v in values:
            out += struct.pack(">H", int(clip(v) * 65535 + 0.5))
        out += struct.pack(">H", pixel[-1])
    return bytes(out)


def write(directory):
    m = common.Manifest(directory)
    rgb = pixels(1, 4)
    gray = pixels(2, 2)

    def add(name, chunks, kind, output, converted, source=None, curve=None,
            color=6):
        samples = rgb if color == 6 else gray
        m.add(name, "ok", make_png(color, samples, chunks),
              expected(samples, kind, output, converted, source, curve))

    def gamma(g):
        return lambda v: v ** g

    para = curve_parametric(3, SRGB_PARAMETERS)
    # Profiles that need no conversion.
    add("icc-srgb-table", [iccp(rgb_profile(SRGB, curve_table(srgb_linear)))],
        KIND_SRGB, OUT_SRGB, 0)
    add("icc-srgb-para", [iccp(rgb_profile(SRGB, para))], KIND_SRGB, OUT_SRGB,
        0)
    add("srgb-chunk", [png.chunk(b"sRGB", b"\0"), gama(100000)], KIND_SRGB,
        OUT_SRGB, 0)
    add("no-chunk", [], KIND_SRGB, OUT_SRGB, 0)
    add("gama-45455", [gama(45455)], KIND_SRGB, OUT_SRGB, 0)
    add("gama-45500", [gama(45500), chrm(SRGB)], KIND_SRGB, OUT_SRGB, 0)
    add("chrm-srgb", [chrm(SRGB)], KIND_SRGB, OUT_SRGB, 0)
    add("cicp-srgb", [png.chunk(b"cICP", b"\x01\x0d\0\x01")], KIND_SRGB,
        OUT_SRGB, 0)
    # Display P3, converted to sRGB; the test also keeps it.
    p3 = matrix(P3)
    add("p3-icc", [iccp(rgb_profile(P3, para))], KIND_P3, OUT_SRGB, 1, p3,
        srgb_linear)
    add("p3-cicp", [png.chunk(b"cICP", b"\x0c\x0d\0\x01"),
                    iccp(rgb_profile(ADOBE, para))], KIND_P3, OUT_SRGB, 1, p3,
        srgb_linear)
    # Other profiles.
    adobe = 563 / 256
    add("adobe", [iccp(rgb_profile(ADOBE, curve_gamma(adobe)))], KIND_OTHER,
        OUT_SRGB, 1, matrix(ADOBE), gamma(adobe))
    add("generic-rgb", [iccp(rgb_profile(GENERIC, curve_gamma(461 / 256)))],
        KIND_OTHER, OUT_SRGB, 1, matrix(GENERIC), gamma(461 / 256))
    add("srgb-primaries-gamma18", [iccp(rgb_profile(SRGB, curve_gamma(1.8)))],
        KIND_OTHER, OUT_SRGB, 1, matrix(SRGB), gamma(461 / 256))
    add("linear", [iccp(rgb_profile(SRGB, b"curv" + bytes(8)))], KIND_OTHER,
        OUT_SRGB, 1, matrix(SRGB), gamma(1))
    add("para0", [iccp(rgb_profile(ADOBE, curve_parametric(0, (2.0,))))],
        KIND_OTHER, OUT_SRGB, 1, matrix(ADOBE), gamma(2.0))
    add("para1", [iccp(rgb_profile(SRGB, curve_parametric(
        1, (2.0, 1.25, -0.25))))], KIND_OTHER, OUT_SRGB, 1, matrix(SRGB),
        lambda v: (1.25 * v - 0.25) ** 2 if v >= 0.2 else 0)
    add("para2", [iccp(rgb_profile(SRGB, curve_parametric(
        2, (2.0, 1.0, -0.25, 0.25))))], KIND_OTHER, OUT_SRGB, 1, matrix(SRGB),
        lambda v: (v - 0.25) ** 2 + 0.25 if v >= 0.25 else 0.25)
    add("para4", [iccp(rgb_profile(SRGB, curve_parametric(
        4, (2.0, 0.5, 0.25, 0.25, 0.5, 0.125, 0.0625))))], KIND_OTHER,
        OUT_SRGB, 1, matrix(SRGB),
        lambda v: (0.5 * v + 0.25) ** 2 + 0.125 if v >= 0.5
        else 0.25 * v + 0.0625)
    add("gama-gamma18", [gama(55556)], KIND_OTHER, OUT_SRGB, 1, matrix(SRGB),
        gamma(100000 / 55556))
    add("gama-and-chrm", [gama(45455), chrm(ADOBE)], KIND_OTHER, OUT_SRGB, 1,
        matrix(ADOBE), gamma(2.2))
    add("chrm-only", [chrm(GENERIC)], KIND_OTHER, OUT_SRGB, 1, matrix(GENERIC),
        srgb_linear)
    # Curves that leave the sRGB curve only between 65 even positions: at the
    # odd entries of a table of 129, and below the limit of a branch.
    def odd_entries(v):
        at = v * 128
        low = min(int(at), 127)

        def entry(i):
            value = srgb_linear(i / 128) + (0.02 if i % 2 else 0)
            return int(round(clip(value) * 65535)) / 65535
        return entry(low) + (entry(low + 1) - entry(low)) * (at - low)

    bumps = curve_table(lambda v: clip(srgb_linear(v) + (
        0.02 if int(round(v * 128)) % 2 else 0)), 129)
    add("table-between", [iccp(rgb_profile(SRGB, bumps))], KIND_OTHER,
        OUT_SRGB, 1, matrix(SRGB), odd_entries)
    add("table-between-p3", [iccp(rgb_profile(P3, bumps))], KIND_OTHER,
        OUT_SRGB, 1, p3, odd_entries)

    def gray_bumps(i):
        value = (i / 128) ** 2.2 + (0.02 if i % 2 else 0)
        return int(round(clip(value) * 65535)) / 65535

    def gray_between(v):
        at = v * 128
        low = min(int(at), 127)
        return gray_bumps(low) + (gray_bumps(low + 1) -
                                  gray_bumps(low)) * (at - low)

    add("gray-table-between", [iccp(profile(
        [(b"kTRC", curve_table(lambda v: gray_bumps(int(round(v * 128))),
                               129))], b"GRAY"))],
        KIND_OTHER, OUT_GRAY, 1, curve=gray_between, color=4)
    branch = curve_parametric(3, (2.4, 1 / 1.055, 0.055 / 1.055, 0.3, 0.015))

    def steep_start(v):
        c, d = int(round(0.3 * 65536)) / 65536, 0.015
        return c * v if v < d else srgb_linear(v) if v > 0.04045 else \
            ((v + 0.055) / 1.055) ** 2.4
    add("para-branch", [iccp(rgb_profile(SRGB, branch))], KIND_OTHER, OUT_SRGB,
        1, matrix(SRGB), steep_start)
    # Accepted: no white point, no illuminant, version 2, a scanner.
    bare = bytearray(rgb_profile(SRGB, para, required=(), version=2,
                                 kind=b"scnr"))
    bare[68:80] = bytes(12)
    add("no-white-point", [iccp(bytes(bare))], KIND_SRGB, OUT_SRGB, 0)
    add("gray-cicp", [png.chunk(b"cICP", b"\x01\x0d\0\x01")], KIND_GRAY,
        OUT_GRAY, 0, color=4)
    # Gray.
    add("gray-none", [], KIND_GRAY, OUT_GRAY, 0, color=4)
    add("gray-srgb", [png.chunk(b"sRGB", b"\0")], KIND_GRAY, OUT_GRAY, 0,
        color=4)
    add("gray-gama", [gama(45455)], KIND_GRAY, OUT_GRAY, 0, color=4)
    add("gray-icc22", [iccp(profile([(b"kTRC", curve_gamma(adobe))],
                                    b"GRAY"))], KIND_GRAY, OUT_GRAY, 0,
        color=4)
    add("gray-icc18", [iccp(profile([(b"kTRC", curve_gamma(461 / 256))],
                                    b"GRAY"))], KIND_OTHER, OUT_GRAY, 1,
        curve=gamma(461 / 256), color=4)
    add("gray-gama18", [gama(55556), chrm(ADOBE)], KIND_OTHER, OUT_GRAY, 1,
        curve=gamma(100000 / 55556), color=4)
    write_errors(m, rgb, gray)
    m.close()


def write_errors(m, rgb, gray):
    good = rgb_profile(ADOBE, curve_gamma(2.2))

    def add(name, message, chunk, color=6):
        m.add(name, message,
              make_png(color, rgb if color == 6 else gray, [chunk]), None)

    def bad(name, message, data):
        add(name, message, iccp(data))

    def patch(data, offset, value):
        return data[:offset] + value + data[offset + len(value):]

    def entry(data, name):
        """The offset of the directory entry of a tag."""
        for i in range(struct.unpack(">I", data[128:132])[0]):
            if data[132 + 12 * i:136 + 12 * i] == name:
                return 132 + 12 * i
        raise ValueError(name)

    def moved(data, name, offset, size):
        return patch(data, entry(data, name) + 4,
                     struct.pack(">II", offset, size))

    at, size = struct.unpack(">II", good[entry(good, b"rXYZ") + 4:][:8])
    bad("version", "unsupported version 5", patch(good, 8, b"\5"))
    bad("class", "unsupported profile class 'link'",
        patch(good, 12, b"link"))
    bad("duplicate", "two tags with the same name",
        rgb_profile(ADOBE, curve_gamma(2.2), [(b"rTRC", curve_gamma(1.8))]))
    bad("overlap", "tags overlap", moved(good, b"gXYZ", at + 4, size))
    bad("overlap-same-start", "tags overlap", moved(good, b"gXYZ", at, 12))
    bad("in-header", "misaligned or in the header",
        moved(good, b"desc", 64, 12))
    bad("in-table", "misaligned or in the header",
        moved(good, b"desc", 132, 12))
    bad("misaligned", "misaligned or in the header",
        moved(good, b"desc", at + 2, 4))
    bad("cut", "cut off", good[:100])
    bad("size-large", "size does not match",
        patch(good, 0, struct.pack(">I", len(good) + 1)))
    bad("size-small", "size does not match",
        patch(good, 0, struct.pack(">I", 8)))
    bad("magic", "not an ICC profile", patch(good, 36, b"acsq"))
    bad("cmyk", "unsupported color space 'CMYK'", patch(good, 16, b"CMYK"))
    bad("lab", "unsupported connection space 'Lab '",
        patch(good, 20, b"Lab "))
    bad("tag-count", "tag table is cut off",
        patch(good, 128, struct.pack(">I", 0x10000000)))
    bad("tag-offset", "outside of the profile",
        patch(good, 136, struct.pack(">I", 0xfffffff0)))
    bad("tag-size", "outside of the profile",
        patch(good, 140, struct.pack(">I", 0xfffffff0)))
    bad("lut", "LUT profiles are not supported (tag 'A2B0')",
        rgb_profile(ADOBE, curve_gamma(2.2), [(b"A2B0", b"mft2" + bytes(60))]))
    bad("no-curve", "no matrix and tone curves",
        profile([(b"rXYZ", xyz_tag((0.4, 0.2, 0.0)))]))
    bad("gray-no-curve", "no matrix and tone curves",
        profile([(b"bkpt", xyz_tag(D50))], b"GRAY"))

    def curves(name, message, curve):
        bad(name, message, rgb_profile(ADOBE, curve))

    curves("curve-type", "unsupported tone curve type 'sf32'",
           b"sf32" + bytes(12))
    curves("curve-short", "tone curve is cut off", b"curv" + bytes(4))
    curves("curve-count", "invalid tone curve",
           b"curv" + bytes(4) + struct.pack(">I", 100) + bytes(8))
    curves("curve-zero", "gamma of 0",
           b"curv" + bytes(4) + struct.pack(">IH", 1, 0))
    curves("para-function", "unsupported parametric tone curve 5",
           curve_parametric(5, (2.0,)))
    curves("para-short", "unsupported parametric tone curve 4",
           curve_parametric(4, (2.0,)))
    curves("para-gamma", "invalid parametric", curve_parametric(0, (0,)))
    curves("para-a", "invalid parametric",
           curve_parametric(1, (2.0, 0, 0)))
    singular = [(n, xyz_tag((0.5, 0.5, 0.5)))
                for n in (b"rXYZ", b"gXYZ", b"bXYZ")]
    singular += [(n, curve_gamma(2.2)) for n in (b"rTRC", b"gTRC", b"bTRC")]
    bad("singular", "do not span", profile(singular))
    bad("colorant", "invalid colorant",
        profile([(b"rXYZ", b"XYZ " + bytes(8))] + singular[1:]))
    add("gray-cicp-p3", "unsupported cICP chunk 12,13,0,1",
        png.chunk(b"cICP", b"\x0c\x0d\0\x01"), color=4)
    add("gray-in-rgb", "a gray profile in a color image",
        iccp(profile([(b"kTRC", curve_gamma(2.2))], b"GRAY")))
    add("rgb-in-gray", "an RGB profile in a gray image", iccp(good), color=4)
    add("cicp-pq", "unsupported cICP chunk 9,16,0,1",
        png.chunk(b"cICP", b"\x09\x10\0\x01"))
    add("cicp-narrow", "unsupported cICP chunk 1,13,0,0",
        png.chunk(b"cICP", b"\x01\x0d\0\0"))
    add("chrm-zero", "invalid cHRM", chrm(((0, 0), (0, 0), (0, 0))))
    add("chrm-line", "invalid cHRM",
        chrm(((0.3, 0.3), (0.3, 0.3), (0.3, 0.3))))
