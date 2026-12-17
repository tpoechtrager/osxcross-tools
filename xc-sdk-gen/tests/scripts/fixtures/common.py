# Helpers of the fixture modules.

import os
import random


class Manifest:
    """The cases of one directory: files <name>.in and <name>.out and the
    line of manifest.txt."""

    def __init__(self, directory):
        self.directory = directory
        self.lines = []
        os.makedirs(directory, exist_ok=True)

    def add(self, name, fmt, data, expected):
        """expected: the bytes that a correct decoder produces, or None if
        it must fail."""
        assert "\t" not in name and " " not in name
        with open(os.path.join(self.directory, name + ".in"), "wb") as f:
            f.write(data)
        if expected is not None:
            with open(os.path.join(self.directory, name + ".out"), "wb") as f:
                f.write(expected)
        self.lines.append("%s\t%s\t%s" % (name, fmt,
                                           "ok" if expected is not None
                                           else "error"))

    def close(self):
        with open(os.path.join(self.directory, "manifest.txt"), "w") as f:
            f.write("\n".join(self.lines) + "\n")


def random_bytes(seed, size):
    return random.Random(seed).getrandbits(8 * size).to_bytes(size, "little") \
        if size else b""


TEXT = (b"The quick brown fox jumps over the lazy dog. "
        b"Pack my box with five dozen liquor jugs.\n")


def text_bytes(seed, size):
    """Text-like data with many repeats at varying distances."""
    rnd = random.Random(seed)
    words = [bytes(rnd.choice(b"abcdefghijklmnopqrstuvwxyz")
                   for _ in range(rnd.randint(2, 9))) for _ in range(300)]
    out = bytearray()
    while len(out) < size:
        out += rnd.choice(words) + b" "
        if rnd.random() < 0.05:
            out += b"\n"
    return bytes(out[:size])
