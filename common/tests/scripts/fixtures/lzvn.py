# Test data for compress/lzvn. There is no LZVN encoder in the Python standard
# library, so the cases are made by a small encoder that follows the
# description of the format in lzvn.h, from a list of operations (literal
# bytes, matches), and by hand-made damaged streams. The expected output is
# what applying the operations gives, never what a decoder says. The opcode
# table below is the one of the format, written by rows of eight opcodes.

import random

from . import common

# d small distance, l large distance, m medium distance, p previous distance,
# t small match, T large match, s small literal, S large literal, N no
# operation, E end of the stream, U not defined.
ROWS = [
    "dddddd" "El", "dddddd" "Nl", "dddddd" "Nl", "dddddd" "Ul",
    "dddddd" "Ul", "dddddd" "Ul", "dddddd" "Ul", "dddddd" "Ul",
    "dddddd" "pl", "dddddd" "pl", "dddddd" "pl", "dddddd" "pl",
    "dddddd" "pl", "dddddd" "pl", "UUUUUUUU", "UUUUUUUU",
    "dddddd" "pl", "dddddd" "pl", "dddddd" "pl", "dddddd" "pl",
    "mmmmmmmm", "mmmmmmmm", "mmmmmmmm", "mmmmmmmm",
    "dddddd" "pl", "dddddd" "pl", "UUUUUUUU", "UUUUUUUU",
    "Ssssssss", "ssssssss", "Ttttttt" "t", "tttttttt",
]
KIND = "".join(ROWS)
assert len(KIND) == 256


def opcodes(kind):
    return [i for i in range(256) if KIND[i] == kind]


def usable(kind, literal, match):
    """The opcodes of 'kind' with that literal and match length (for the
    kinds with the fields in the first byte: d, l, p)."""
    return [o for o in opcodes(kind)
            if o >> 6 == literal and ((o >> 3) & 7) + 3 == match]


class Stream:
    """Applies operations to the output and writes their encoding."""

    def __init__(self):
        self.out = bytearray()
        self.data = bytearray()
        self.last = 0

    def _copy(self, distance, length):
        assert 1 <= distance <= len(self.data)
        for _ in range(length):
            self.data.append(self.data[-distance])

    def literal(self, data):
        """Literal bytes only, in as many opcodes as needed."""
        while data:
            n = min(len(data), 271)
            part, data = data[:n], data[n:]
            if n < 16:
                self.out.append(0xe0 | n)
            else:
                self.out += bytes([0xe0, n - 16])
            self.out += part
            self.data += part

    def match(self, distance, length, literal=b"", form=None):
        """A match after up to 3 literal bytes, with the form that fits
        (small, medium or large distance) or the one that is asked for."""
        n = len(literal)
        assert n <= 3
        small = usable("d", n, length) if 3 <= length <= 10 else []
        large = usable("l", n, length) if 3 <= length <= 10 else []
        if form is None:
            if small and distance < 1536:
                form = "d"
            elif 3 <= length <= 34 and distance < 16384:
                form = "m"
            else:
                form = "l"
        if form == "d":
            op = small[0]
            self.out += bytes([op | (distance >> 8), distance & 255])
            assert KIND[op | (distance >> 8)] == "d"
        elif form == "m":
            assert 3 <= length <= 34 and distance < 16384
            m = length - 3
            op = 0xa0 | (n << 3) | (m >> 2)
            self.out += bytes([op, (m & 3) | ((distance & 63) << 2),
                               distance >> 6])
        else:
            assert large
            self.out += bytes([large[0], distance & 255, distance >> 8])
        self.out += literal
        self.data += literal
        self._copy(distance, length)
        self.last = distance

    def previous(self, length, literal=b""):
        """A match with the distance of the opcode before."""
        n = len(literal)
        if n == 0 and length <= 271:
            if length < 16:
                self.out.append(0xf0 | length)
            else:
                self.out += bytes([0xf0, length - 16])
        else:
            op = usable("p", n, length)[0]
            self.out += bytes([op]) + literal
            self.data += literal
        self._copy(self.last, length)

    def nop(self, which=0x0e):
        self.out.append(which)

    def end(self):
        self.out += bytes([0x06]) + bytes(7)
        return bytes(self.out), bytes(self.data)


def compress(data):
    """A stream for 'data' that finds repeats of 4 bytes or more at
    distances up to 65535 (greedy, with a table of the last place of each 4
    bytes), for the fixtures of files and blocks that need real LZVN data."""
    s = Stream()
    last = {}
    pending = bytearray()
    i = 0
    while i < len(data):
        key = bytes(data[i:i + 4])
        j = last.get(key) if len(key) == 4 else None
        length = 0
        if j is not None and i - j <= 65535:
            while (i + length < len(data) and length < 271 and
                   data[j + length] == data[i + length]):
                length += 1
        if length >= 4:
            distance = i - j
            # The literal bytes first: in as many literal opcodes as needed.
            if pending:
                s.literal(bytes(pending))
                pending = bytearray()
            s.match(distance, min(length, 10))
            if length > 10:
                s.previous(length - 10)
            for k in range(i, i + length):
                last[bytes(data[k:k + 4])] = k
            i += length
        else:
            last[key] = i
            pending.append(data[i])
            i += 1
    if pending:
        s.literal(bytes(pending))
    packed, produced = s.end()
    assert produced == bytes(data)
    return packed


def random_stream(seed, size):
    """Random operations until about 'size' bytes of output."""
    rnd = random.Random(seed)
    s = Stream()
    s.literal(common.random_bytes("lzvn%d" % seed, 20))
    while len(s.data) < size:
        pick = rnd.random()
        distance = max(1, min(rnd.choice([1, 2, 7, 100, 1535, 1536, 2047,
                                          2048, 16383, 16384, 40000, 65535]),
                              len(s.data)))
        if pick < 0.2:
            n = rnd.choice([1, 2, 15, 16, 17, 40, 271, 272, 300])
            s.literal(common.text_bytes("t%d-%d" % (seed, len(s.data)),
                                        n)[:n])
        elif pick < 0.55:
            lit = bytes(rnd.getrandbits(8) for _ in range(rnd.randint(0, 3)))
            length = rnd.choice([3, 4, 5, 8, 10, 11, 20, 34, 100, 271])

            if length > 34:
                s.match(distance, 10)
                s.previous(length)
            elif length > 10:
                s.match(min(distance, 16383), length, lit, "m")
            elif usable("l", len(lit), length):
                s.match(distance, length, lit)
            else:
                s.match(distance, length)
        elif pick < 0.8:
            if s.last:
                s.previous(rnd.choice([1, 2, 3, 9, 15, 16, 17, 100, 271]))
        elif pick < 0.9:
            lit = bytes(rnd.getrandbits(8) for _ in range(rnd.randint(1, 3)))
            length = rnd.randint(3, 8)
            if s.last and usable("p", len(lit), length):
                s.previous(length, lit)
        else:
            s.nop(rnd.choice([0x0e, 0x16]))
    return s.end()


def write(directory):
    m = common.Manifest(directory)

    s = Stream()
    m.add("empty", "lzvn", *s.end()[:1], b"")

    s = Stream()
    for n in (1, 2, 14, 15, 16, 17, 100, 271, 272, 600):
        s.literal(common.text_bytes("lit%d" % n, n)[:n])
    packed, data = s.end()
    m.add("literals", "lzvn", packed, data)

    # Every length of a match with each way to give the distance.
    s = Stream()
    s.literal(common.text_bytes("seed", 6000)[:6000])
    for form in ("d", "m", "l"):
        for length in range(3, 11):
            for lit in (b"", b"a", b"bc", b"def"):
                if form == "m" or usable("d" if form == "d" else "l",
                                         len(lit), length):
                    s.match(300 if form != "m" else 5000, length, lit, form)
    for length in range(11, 35):
        s.match(1000, length, b"", "m")
    s.match(len(s.data), 10, b"", "l")
    packed, data = s.end()
    m.add("matches", "lzvn", packed, data)

    # The previous distance: matches without a literal, and with one.
    s = Stream()
    s.literal(common.text_bytes("prev", 200)[:200])
    s.match(150, 5)
    for length in (1, 2, 15, 16, 17, 100, 271):
        s.previous(length)
    for lit in (b"x", b"yz", b"uvw"):
        for length in range(3, 9):
            if usable("p", len(lit), length):
                s.previous(length, lit)
    packed, data = s.end()
    m.add("previous-distance", "lzvn", packed, data)

    # Overlapping matches repeat the bytes: a distance of 1 is a run.
    s = Stream()
    s.literal(b"ab")
    s.match(1, 10)
    s.match(2, 10)
    s.previous(271)
    packed, data = s.end()
    m.add("overlap", "lzvn", packed, data)

    s = Stream()
    s.literal(b"abc")
    s.nop(0x0e)
    s.match(3, 6)
    s.nop(0x16)
    s.literal(b"d")
    packed, data = s.end()
    m.add("nop", "lzvn", packed, data)

    for seed in range(40):
        packed, data = random_stream(seed, [100, 1000, 5000, 70000][seed % 4])
        m.add("random-%d" % seed, "lzvn", packed, data)

    # The bytes after the end opcode are not read.
    packed, data = random_stream(1, 300)
    m.add("junk-after-end", "lzvn", packed + b"\x06junk", data)
    # An end opcode whose last byte is not zero, without output, so that the
    # one byte of room that the test gives is enough.
    m.add("nonzero-end-opcode", "lzvn", b"\x06" + bytes(6) + b"\x01", None)

    # Every opcode after 64 literal bytes and a match that sets the
    # distance. A defined opcode gets its operands and literal; the others
    # are an error.
    for opc in range(256):
        kind = KIND[opc]
        s = Stream()
        s.literal(common.text_bytes("all", 2000)[:2000])
        s.match(7, 4)
        if kind in "dlmp":
            if kind == "d":
                lit = opc >> 6
                length = ((opc >> 3) & 7) + 3
                body = bytes([opc, 9]) + b"xyz"[:lit]
                s.out += body
                s.data += b"xyz"[:lit]
                s._copy(((opc & 7) << 8) | 9, length)
            elif kind == "l":
                lit = opc >> 6
                length = ((opc >> 3) & 7) + 3
                s.out += bytes([opc, 9, 0]) + b"xyz"[:lit]
                s.data += b"xyz"[:lit]
                s._copy(9, length)
            elif kind == "m":
                lit = (opc >> 3) & 3
                low = 2
                length = (((opc & 7) << 2) | low) + 3
                distance = 11 + 64 * 3
                s.out += bytes([opc, low | ((distance & 63) << 2),
                                distance >> 6]) + b"xyz"[:lit]
                s.data += b"xyz"[:lit]
                s._copy(distance, length)
            else:
                lit = opc >> 6
                length = ((opc >> 3) & 7) + 3
                s.out += bytes([opc]) + b"xyz"[:lit]
                s.data += b"xyz"[:lit]
                s._copy(s.last, length)
            packed, data = s.end()
            m.add("opcode-%02x" % opc, "lzvn", packed, data)
        elif kind in "tTsSN":
            if kind == "t":
                s.out.append(opc)
                s._copy(7, opc & 15)
            elif kind == "T":
                s.out += bytes([opc, 3])
                s._copy(7, 19)
            elif kind == "s":
                s.out += bytes([opc]) + b"0123456789abcdef"[:opc & 15]
                s.data += b"0123456789abcdef"[:opc & 15]
            elif kind == "S":
                s.out += bytes([opc, 4]) + bytes(range(20))
                s.data += bytes(range(20))
            else:
                s.out.append(opc)
            packed, data = s.end()
            m.add("opcode-%02x" % opc, "lzvn", packed, data)
        elif kind == "E":
            m.add("opcode-%02x" % opc, "lzvn", bytes(s.out) + bytes([opc]) +
                  bytes(7), bytes(s.data))
        else:
            m.add("opcode-%02x" % opc, "lzvn", bytes(s.out) + bytes([opc]) +
                  bytes(8), None)

    # Damaged streams.
    base = Stream()
    base.literal(common.text_bytes("dmg", 100)[:100])
    base.match(50, 20)
    good, _ = base.end()
    m.add("no-end", "lzvn", good[:-8], None)
    m.add("short-end", "lzvn", good[:-3], None)
    m.add("empty-input", "lzvn", b"", None)
    m.add("literal-beyond-input", "lzvn", bytes([0xe0, 200]) + bytes(20) +
          bytes([6]) + bytes(7), None)
    m.add("distance-zero", "lzvn", bytes([0xe3]) + b"abc" + bytes([0x00, 0x00])
          + bytes([6]) + bytes(7), None)
    m.add("distance-too-far", "lzvn", bytes([0xe3]) + b"abc" +
          bytes([0x00, 0x05]) + bytes([6]) + bytes(7), None)
    m.add("previous-without-distance", "lzvn", bytes([0xe3]) + b"abc" +
          bytes([0xf5]) + bytes([6]) + bytes(7), None)
    m.add("literal-before-bad-match", "lzvn", bytes([0xe3]) + b"abc" +
          bytes([0x00, 0x00]), None)
    m.close()
