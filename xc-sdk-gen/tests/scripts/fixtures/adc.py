# Test data for compress/adc. There is no ADC encoder in the Python standard
# library or in the usual tools, so the cases are made by a small encoder that
# follows the description of the format (three kinds of items), and by hand-
# made damaged streams. The expected output is what the encoder was given.

import random

from . import common


class Encoder:
    """Writes ADC items the way the format describes them."""

    def __init__(self):
        self.out = bytearray()
        self.data = bytearray()

    def literal(self, data):
        for i in range(0, len(data), 128):
            part = data[i:i + 128]
            self.out.append(0x80 | (len(part) - 1))
            self.out += part
            self.data += part

    def copy(self, length, distance):
        """Copies 'length' bytes from 'distance' bytes back (distance >= 1)."""
        assert distance >= 1
        if 3 <= length <= 18 and distance <= 1024:
            d = distance - 1
            self.out.append(((length - 3) << 2) | (d >> 8))
            self.out.append(d & 255)
        else:
            assert 4 <= length <= 67 and distance <= 65536
            d = distance - 1
            self.out.append(0x40 | (length - 4))
            self.out.append(d >> 8)
            self.out.append(d & 255)
        for _ in range(length):
            self.data.append(self.data[-distance])


def write(directory):
    m = common.Manifest(directory)

    e = Encoder()
    m.add("empty", "adc", b"", b"")

    e = Encoder()
    e.literal(b"x")
    m.add("one-literal", "adc", bytes(e.out), bytes(e.data))

    e = Encoder()
    e.literal(common.text_bytes("adc", 300))
    m.add("literals-over-128", "adc", bytes(e.out), bytes(e.data))

    # Overlapping copies: a run of one byte, and a repeating pattern.
    e = Encoder()
    e.literal(b"a")
    e.copy(67, 1)
    e.copy(18, 1)
    e.literal(b"abc")
    e.copy(40, 3)
    m.add("overlap", "adc", bytes(e.out), bytes(e.data))

    # The limits of both copy items.
    rnd = random.Random("adc")
    e = Encoder()
    e.literal(bytes(rnd.getrandbits(8) for _ in range(128)) * 600)
    e.copy(3, 1024)
    e.copy(18, 1024)
    e.copy(18, 1)
    e.copy(4, 1025)
    e.copy(67, 65536)
    e.copy(4, 65536)
    e.copy(3, 3)
    m.add("limits", "adc", bytes(e.out), bytes(e.data))

    # A longer mixture.
    e = Encoder()
    for _ in range(600):
        kind = rnd.random()
        if len(e.data) < 5 or kind < 0.3:
            e.literal(bytes(rnd.getrandbits(8)
                            for _ in range(rnd.randint(1, 200))))
        else:
            dist = rnd.randint(1, min(len(e.data), 65536))
            if dist <= 1024 and rnd.random() < 0.5:
                e.copy(rnd.randint(3, 18), dist)
            else:
                e.copy(rnd.randint(4, 67), dist)
    m.add("mixture", "adc", bytes(e.out), bytes(e.data))

    # Errors.
    m.add("truncated-literal", "adc", b"\x85abc", None)
    m.add("truncated-3-byte", "adc", b"\x80a\x40\x00", None)
    m.add("truncated-2-byte", "adc", b"\x80a\x04", None)
    m.add("copy-before-start", "adc", b"\x80a\x04\x01", None)
    m.add("copy-before-start-3", "adc", b"\x80a\x40\x00\x05", None)
    m.add("copy-from-empty", "adc", b"\x04\x00", None)
    m.close()
