# Test data for compress/zlib (it uses the zlib cases, not the raw deflate
# ones): streams from Python's zlib, from a small deflate encoder with exact
# control of the symbols (to reach every length and distance), and damaged
# copies. The expected output always comes from Python's zlib, or from the
# token list that the encoder was given (and is then checked with zlib).

import gzip
import os
import random
import struct
import zlib

from . import common


def compress(data, level=6, wbits=15, strategy=zlib.Z_DEFAULT_STRATEGY,
             memlevel=8):
    c = zlib.compressobj(level, zlib.DEFLATED, wbits, memlevel, strategy)
    return c.compress(data) + c.flush()


class BitWriter:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.count = 0

    def bits(self, value, count):
        """Least significant bit first, as deflate packs everything but
        Huffman codes."""
        self.acc |= value << self.count
        self.count += count
        while self.count >= 8:
            self.out.append(self.acc & 255)
            self.acc >>= 8
            self.count -= 8

    def code(self, value, length):
        """A Huffman code: most significant bit first."""
        reverse = int(format(value, "0%db" % length)[::-1], 2)
        self.bits(reverse, length)

    def align(self):
        """Pads to a byte with zero bits."""
        if self.count:
            self.bits(0, 8 - self.count)

    def finish(self):
        if self.count:
            self.out.append(self.acc & 255)
            self.acc = 0
            self.count = 0
        return bytes(self.out)


LENGTH_BASE = [3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35,
               43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258]
LENGTH_EXTRA = [0] * 8 + [1] * 4 + [2] * 4 + [3] * 4 + [4] * 4 + [5] * 4 + [0]
DIST_BASE = [1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257,
             385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289,
             16385, 24577]
DIST_EXTRA = [0, 0, 0, 0] + [i for i in range(1, 14) for _ in range(2)]


def fixed_literal(w, symbol):
    if symbol < 144:
        w.code(0x30 + symbol, 8)
    elif symbol < 256:
        w.code(0x190 + symbol - 144, 9)
    elif symbol < 280:
        w.code(symbol - 256, 7)
    else:
        w.code(0xc0 + symbol - 280, 8)


def fixed_block(tokens, last=True, writer=None):
    """A block with the fixed code. A token is a byte (literal) or a
    (length, distance) tuple. Returns (deflate bytes, expected output); with
    a 'writer' the block is added to it, and the bytes are None."""
    w = writer or BitWriter()
    out = bytearray()
    w.bits(1 if last else 0, 1)
    w.bits(1, 2)
    for t in tokens:
        if isinstance(t, tuple):
            length, dist = t
            assert 3 <= length <= 258 and 1 <= dist <= 32768
            assert dist <= len(out)
            i = max(k for k in range(29) if LENGTH_BASE[k] <= length)
            if length == 258:
                i = 28
            fixed_literal(w, 257 + i)
            w.bits(length - LENGTH_BASE[i], LENGTH_EXTRA[i])
            j = max(k for k in range(30) if DIST_BASE[k] <= dist)
            w.code(j, 5)
            w.bits(dist - DIST_BASE[j], DIST_EXTRA[j])
            for _ in range(length):
                out.append(out[-dist])
        else:
            fixed_literal(w, t)
            out.append(t)
    fixed_literal(w, 256)
    return (w.finish() if writer is None else None), bytes(out)


def checked(raw, expected):
    """The reference decoder must agree with the encoder here."""
    assert zlib.decompress(raw, -15) == expected
    return raw


def wrap_zlib(raw, data):
    return (b"\x78\x9c" + raw + zlib.adler32(data).to_bytes(4, "big"))


def distance_cases(m):
    # Every distance from 1 to 32768, with lengths that cycle through all
    # of 3..258, behind 32768 random bytes.
    rnd = random.Random("distances")
    head = [rnd.getrandbits(8) for _ in range(32768)]
    tokens = list(head)
    for i, dist in enumerate(range(1, 32769)):
        tokens.append((3 + i % 256, dist))
    raw, out = fixed_block(tokens)
    m.add("all-distances-raw", "raw", checked(raw, out), out)
    m.add("all-distances-zlib", "zlib", wrap_zlib(raw, out), out)
    # Every length symbol at the longest and the shortest distance.
    tokens = [rnd.getrandbits(8) for _ in range(40000)]
    for length in range(3, 259):
        tokens.append((length, 1))
        tokens.append((length, 32768))
    raw, out = fixed_block(tokens)
    m.add("all-lengths-raw", "raw", checked(raw, out), out)
    # A match that crosses 32768 bytes of output more than once.
    tokens = [1, 2, 3] + [(258, 3)] * 400
    raw, out = fixed_block(tokens)
    m.add("overlap-raw", "raw", checked(raw, out), out)


def canonical(lengths):
    """The canonical Huffman codes of RFC 1951 for the lengths (0: none)."""
    counts = [0] * 16
    for length in lengths:
        counts[length] += 1
    counts[0] = 0
    code = 0
    first = [0] * 16
    for bits in range(1, 16):
        code = (code + counts[bits - 1]) << 1
        first[bits] = code
    codes = {}
    for symbol, length in enumerate(lengths):
        if length:
            codes[symbol] = first[length]
            first[length] += 1
    return codes


def balanced_lengths(symbols):
    """Lengths of a complete code for a set of symbols (two or more)."""
    k = len(symbols)
    m = (k - 1).bit_length()
    short = (1 << m) - k
    return {sym: m - 1 if i < short else m
            for i, sym in enumerate(sorted(symbols))}


CODE_LENGTH_ORDER = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2,
                     14, 1, 15]


def run_length_encode(sequence):
    """The code length symbols of the lengths as deflate writes them, the
    literal and distance lengths as one sequence: [(symbol, extra value,
    extra bits)]. Runs of zeros use 17 and 18, runs of another value 16."""
    out = []
    i = 0
    while i < len(sequence):
        value = sequence[i]
        run = 1
        while i + run < len(sequence) and sequence[i + run] == value:
            run += 1
        if value == 0 and run >= 3:
            take = min(run, 138)
            out.append((18, take - 11, 7) if take >= 11
                       else (17, take - 3, 3))
        elif value != 0 and run >= 4:
            out.append((value, 0, 0))
            take = min(run - 1, 6)
            out.append((16, take - 3, 2))
            take += 1
        else:
            out.append((value, 0, 0))
            take = 1
        i += take
    return out


def dynamic_block(literal_lengths, distance_lengths, symbols, cl=None,
                  rle=False, coded=None, last=True, writer=None):
    """A last block with a dynamic code with exactly these lengths (257 to
    286 literal and length symbols, 1 to 32 distance symbols), whose
    code length code is complete unless 'cl' (symbol: length) says
    otherwise. 'symbols' are the literal and length symbols to write (no
    extra bits). With a 'writer' the block is added to it, not the last
    one unless 'last', and the result is None. With 'rle' the lengths are written with the repeat codes
    16 to 18, which then also run across the end of the literal lengths.
    'coded' is the list of code length symbols, as run_length_encode()
    gives it, if they are not the lengths one by one. Returns the deflate
    bytes."""
    sequence = literal_lengths + distance_lengths
    if coded is None:
        coded = run_length_encode(sequence) if rle else [(v, 0, 0) for v in
                                                          sequence]
    cl = cl or balanced_lengths(set(sym for sym, _, _ in coded))
    cl_lengths = [cl.get(i, 0) for i in range(19)]
    count = max(i for i, sym in enumerate(CODE_LENGTH_ORDER)
                if cl_lengths[sym]) + 1
    w = writer or BitWriter()
    w.bits(1 if last else 0, 1)
    w.bits(2, 2)
    w.bits(len(literal_lengths) - 257, 5)
    w.bits(len(distance_lengths) - 1, 5)
    w.bits(max(count, 4) - 4, 4)
    for i in range(max(count, 4)):
        w.bits(cl_lengths[CODE_LENGTH_ORDER[i]], 3)
    cl_codes = canonical(cl_lengths)
    for symbol, extra, extra_bits in coded:
        w.code(cl_codes[symbol], cl_lengths[symbol])
        if extra_bits:
            w.bits(extra, extra_bits)
    codes = canonical(literal_lengths)
    for symbol in symbols:
        w.code(codes[symbol], literal_lengths[symbol])
    return w.finish() if writer is None else None


def huffman_cases(m):
    """Codes with a single symbol and incomplete codes. The expectation
    (and every rejection) is that of Python's zlib."""
    def case(name, raw):
        try:
            out = zlib.decompress(raw, -15)
        except zlib.error:
            out = None
        m.add(name + "-raw", "raw", raw, out)
        # Reject cases are also gzip members, with the CRC of an empty output.
        if out is None:
            m.add(name + "-gzip", "gzip", gzip_member(raw, b""), None)
        return out

    eob = [0] * 256 + [1]
    # Only the end-of-block code, of one bit, and one distance code of one
    # bit: zlib accepts it.
    assert case("huffman-eob-only", dynamic_block(eob, [1], [256])) == b""
    # The same with no distance code at all.
    assert case("huffman-no-distance", dynamic_block(eob, [0], [256])) == b""
    # A literal and the end of the block with one bit each.
    lits = [0] * 97 + [1] + [0] * 158 + [1]
    assert case("huffman-two-literals",
                dynamic_block(lits, [0], [97, 97, 256])) == b"aa"
    # A single code that is not one bit long, in the literals or distances.
    assert case("huffman-eob-two-bits",
                dynamic_block([0] * 256 + [2], [1], [256])) is None
    assert case("huffman-distance-two-bits",
                dynamic_block(eob, [2], [256])) is None
    assert case("huffman-distance-three-symbols-incomplete",
                dynamic_block(eob, [2, 2, 0, 0, 0], [256])) is None
    # An incomplete literal code with two symbols.
    assert case("huffman-literals-incomplete",
                dynamic_block([0] * 97 + [1] + [0] * 158 + [2], [0],
                              [256])) is None
    # An incomplete code of the code lengths.
    assert case("huffman-code-length-incomplete",
                dynamic_block(eob, [1], [256], cl={0: 1, 1: 2})) is None
    # Repeat codes that run from the literal lengths into the distance
    # lengths: the zeros at the end of the literals and at the start of the
    # distances are one run of 34, and a length that is repeated.
    lit = [0] * 97 + [1, 2] + [0] * 157 + [2] + [0] * 29
    assert len(lit) == 286
    assert case("huffman-zero-run-crosses",
                dynamic_block(lit, [0] * 5 + [1], [97, 98, 256],
                              rle=True)) == b"ab"
    twos = [0] * 97 + [2, 2, 2] + [0] * 156 + [2]
    assert len(twos) == 257
    assert case("huffman-repeat-crosses",
                dynamic_block(twos, [2, 2, 2, 2], [97, 98, 99, 256],
                              rle=True)) == b"abc"
    # A repeat that reaches past the last length.
    tail = run_length_encode(lit + [1])
    tail = tail[:-1] + [(18, 0, 7)]
    assert case("huffman-repeat-too-long",
                dynamic_block(lit, [1], [97, 98, 256], coded=tail)) is None
    # A length code without a distance code, followed by a match.
    assert case("huffman-match-without-distance",
                dynamic_block([0] * 97 + [2, 2] + [0] * 157 + [2, 2], [0],
                              [97, 257, 256])) is None
    # 31 distance codes, the last two unused: RFC 1951 allows it, zlib and
    # this decoder do not.
    assert case("huffman-31-distances",
                dynamic_block(eob, [1] + [0] * 30, [256])) is None


def stored_block(w, data, last=False):
    w.bits(1 if last else 0, 1)
    w.bits(0, 2)
    w.align()
    w.bits(len(data), 16)
    w.bits(len(data) ^ 0xffff, 16)
    for byte in data:
        w.bits(byte, 8)


def block_mix_cases(m):
    """Blocks of the three kinds one after the other, with many empty fixed
    blocks between them: the fixed codes are built once, the codes of a
    dynamic block replace them and are replaced again."""
    w = BitWriter()
    out = bytearray()
    lit = [0] * 97 + [2, 2] + [0] * 157 + [2, 2]   # a, b, end, length 3
    eob = [0] * 256 + [1]
    for i in range(20):
        _, o = fixed_block([97 + i % 5, 98, (3, 2)], last=False, writer=w)
        out += o
        for _ in range(300):
            fixed_block([], last=False, writer=w)
        dynamic_block(lit, [1, 0], [97, 98, 256], last=False, writer=w)
        out += b"ab"
        dynamic_block(eob, [0], [256], last=False, writer=w)
        stored_block(w, b"stored%d" % i)
        out += b"stored%d" % i
    _, o = fixed_block([99, (5, 1)], last=True, writer=w)
    out += o
    raw = checked(w.finish(), bytes(out))
    m.add("block-mix-raw", "raw", raw, bytes(out))


def zlib_cases(m):
    sizes = [0, 1, 2, 3, 100, 1000, 32767, 32768, 32769, 65535, 65536, 300000]
    for kind in ("text", "random", "zeros", "pattern"):
        for size in sizes:
            if kind == "text":
                data = common.text_bytes(size, size)
            elif kind == "random":
                data = common.random_bytes(size, size)
            elif kind == "zeros":
                data = bytes(size)
            else:
                data = (common.TEXT * (size // 50 + 1))[:size]
            for level in (0, 1, 6, 9):
                if size > 70000 and level not in (0, 6):
                    continue
                name = "%s-%d-l%d" % (kind, size, level)
                m.add(name + "-zlib", "zlib", compress(data, level), data)
                m.add(name + "-raw", "raw",
                      compress(data, level, wbits=-15), data)
    data = common.text_bytes("strategies", 100000)
    for sname, strategy in (("filtered", zlib.Z_FILTERED),
                            ("huffman", zlib.Z_HUFFMAN_ONLY),
                            ("rle", zlib.Z_RLE), ("fixed", zlib.Z_FIXED)):
        m.add("strategy-" + sname, "zlib",
              compress(data, 6, strategy=strategy), data)
        m.add("strategy-%s-raw" % sname, "raw",
              compress(data, 6, -15, strategy=strategy), data)
    for wbits in range(9, 16):
        m.add("wbits-%d" % wbits, "zlib", compress(data, 6, wbits), data)
    for memlevel in (1, 5, 9):
        m.add("memlevel-%d" % memlevel, "zlib",
              compress(data, 6, memlevel=memlevel), data)
    # Several blocks, stored and empty ones in between (flushes).
    c = zlib.compressobj(6, zlib.DEFLATED, -15)
    pieces = [common.text_bytes(i, 3000 + i * 997) for i in range(8)]
    raw = b""
    for i, piece in enumerate(pieces):
        raw += c.compress(piece)
        raw += c.flush(zlib.Z_SYNC_FLUSH if i % 2 else zlib.Z_FULL_FLUSH)
    raw += c.flush()
    m.add("flushes-raw", "raw", raw, b"".join(pieces))
    # Hand made: the shortest streams.
    m.add("empty-stored-raw", "raw", b"\x01\x00\x00\xff\xff", b"")
    m.add("empty-fixed-raw", "raw", b"\x03\x00", b"")
    m.add("a-fixed-raw", "raw", b"\x4b\x04\x00", b"a")
    m.add("empty-zlib", "zlib", b"\x78\x9c\x03\x00\x00\x00\x00\x01", b"")
    # The code length code with one code, and a distance code that has one
    # code of one bit, which zlib accepts.
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9, zlib.Z_HUFFMAN_ONLY)
    data = b"aaaaaaaaaa" * 100
    m.add("huffman-single-raw", "raw", c.compress(data) + c.flush(), data)


def damaged_cases(m, sources):
    """Copies of good streams with one change. The reference decides
    whether the result is an error."""
    rnd = random.Random("damage")
    n = 0
    for name, fmt, data in sources:
        wbits = 15 if fmt == "zlib" else -15
        for i in range(60):
            bad = bytearray(data)
            kind = rnd.choice(("flip", "flip", "flip", "cut", "byte"))
            if kind == "flip":
                pos = rnd.randrange(len(bad))
                bad[pos] ^= 1 << rnd.randrange(8)
            elif kind == "byte":
                pos = rnd.randrange(len(bad))
                bad[pos] = rnd.randrange(256)
            else:
                del bad[rnd.randrange(len(bad)):]
            try:
                d = zlib.decompressobj(wbits)
                out = d.decompress(bytes(bad))
                ok = d.eof
            except zlib.error:
                ok = False
            m.add("damaged-%s-%d" % (name, n), fmt, bytes(bad),
                  out if ok else None)
            n += 1


def gzip_member(raw, data, flags=0, extra=b""):
    """A gzip member of a raw deflate stream, with the header fields that
    the flags ask for (the fields are in 'extra' in the order of the
    standard) and the CRC-32 and the size of 'data'."""
    header = b"\x1f\x8b\x08" + bytes([flags]) + bytes(4) + b"\x00\x03"
    return (header + extra + raw +
            struct.pack("<II", zlib.crc32(data) & 0xffffffff,
                        len(data) & 0xffffffff))


def gzip_cases(m, directory):
    """Every good raw case as a gzip member (the expectation is checked with
    Python's gzip), and gzip files with header fields and several members."""
    raws = []
    for line in m.lines:
        name, fmt, expect = line.split("\t")
        if fmt == "raw" and expect == "ok" and not name.startswith("damaged"):
            raws.append((name[:-4] if name.endswith("-raw") else name,
                         open(os.path.join(directory, name + ".in"),
                              "rb").read(),
                         open(os.path.join(directory, name + ".out"),
                              "rb").read()))
    for name, raw, data in raws:
        member = gzip_member(raw, data)
        assert gzip.decompress(member) == data
        m.add(name + "-gzip", "gzip", member, data)

    text = common.text_bytes(7, 5000)
    raw = compress(text, 6, -15)
    fields = [("fname", 8, b"name.txt\0"), ("fcomment", 16, b"a comment\0"),
              ("fextra", 4, struct.pack("<H", 6) + b"AB\x02\x00xy")]
    for name, flag, extra in fields:
        member = gzip_member(raw, text, flag, extra)
        assert gzip.decompress(member) == text
        m.add("header-" + name + "-gzip", "gzip", member, text)
    # The CRC of the header: the low 16 bits of the CRC-32 of the header
    # bytes before it. A valid one, and one that is wrong (zlib: "header crc
    # mismatch").
    def with_header_crc(flags, extra, damage=0):
        head = (b"\x1f\x8b\x08" + bytes([flags | 2]) + bytes(4) +
                b"\x00\x03" + extra)
        crc = (zlib.crc32(head) & 0xffff) ^ damage
        return head + struct.pack("<H", crc) + raw + struct.pack(
            "<II", zlib.crc32(text) & 0xffffffff, len(text))

    member = with_header_crc(0, b"")
    assert zlib.decompress(member, 31) == text
    m.add("header-fhcrc-gzip", "gzip", member, text)
    bad = with_header_crc(0, b"", damage=1)
    try:
        zlib.decompress(bad, 31)
        assert False
    except zlib.error:
        pass
    m.add("header-fhcrc-wrong-gzip", "gzip", bad, None)
    # All of them, in the order of the standard (extra, name, comment, crc).
    extra = b"".join(e for n, f, e in (fields[2], fields[0], fields[1]))
    member = with_header_crc(4 | 8 | 16, extra)
    assert zlib.decompress(member, 31) == text
    m.add("header-all-gzip", "gzip", member, text)
    bad = with_header_crc(4 | 8 | 16, extra, damage=0x8000)
    m.add("header-all-wrong-crc-gzip", "gzip", bad, None)

    # Members one after the other, also an empty one.
    other = common.random_bytes(8, 3000)
    empty = gzip_member(b"\x03\x00", b"")
    both = (gzip_member(raw, text) + empty +
            gzip_member(compress(other, 1, -15), other))
    assert gzip.decompress(both) == text + other
    m.add("members-gzip", "gzip", both, text + other)

    # The second member of two has a wrong CRC.
    second = bytearray(gzip_member(compress(other, 1, -15), other))
    second[-5] ^= 0x40
    m.add("damaged-second-member-gzip", "gzip",
          gzip_member(raw, text) + bytes(second), None)
    # The second member is cut off in its trailer.
    m.add("cut-second-member-gzip", "gzip",
          gzip_member(raw, text) + bytes(second)[:-3], None)

    # A changed CRC or size (the last byte of the size) is an error.
    good = gzip_member(raw, text)
    for label, pos in (("crc", len(good) - 8), ("size", len(good) - 1)):
        bad = bytearray(good)
        bad[pos] ^= 1
        try:
            gzip.decompress(bytes(bad))
            assert False
        except (OSError, EOFError):
            pass
        m.add("damaged-%s-gzip" % label, "gzip", bytes(bad), None)


def write(directory):
    m = common.Manifest(directory)
    distance_cases(m)
    zlib_cases(m)
    huffman_cases(m)
    block_mix_cases(m)
    sources = []
    for name, data in (("text", common.text_bytes(1, 6000)),
                       ("random", common.random_bytes(2, 2000)),
                       ("mixed", common.text_bytes(3, 3000) +
                        common.random_bytes(4, 500) + bytes(2000))):
        for level in (1, 6, 9, 0):
            sources.append(("%s-l%d-zlib" % (name, level), "zlib",
                            compress(data, level)))
            sources.append(("%s-l%d-raw" % (name, level), "raw",
                            compress(data, level, -15)))
    for name in ("strategy-fixed", "strategy-huffman"):
        pass
    damaged_cases(m, sources)
    gzip_cases(m, directory)
    m.close()
