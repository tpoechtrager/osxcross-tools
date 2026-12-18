# Shared by the fixture generators: where the data goes and how it is written.

import os
import random
import shutil

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Where the data goes (--out)
DATA_DIR = os.path.join(os.path.dirname(HERE), 'obj', 'data')


def write_file(path, data):
    """Writes bytes (or str as UTF-8), creating the directory."""
    if isinstance(data, str):
        data = data.encode('utf-8')

    directory = os.path.dirname(path)

    if not os.path.isdir(directory):
        os.makedirs(directory)

    with open(path, 'wb') as f:
        f.write(data)


def clean_dir(path):
    """Empties a generated directory so that removed cases disappear."""
    if os.path.isdir(path):
        shutil.rmtree(path)

    os.makedirs(path)


def quote_bytes(data):
    out = ['"']

    for b in bytearray(data):
        if b in (0x22, 0x5c) or b < 0x20 or b >= 0x7f:
            out.append('\\x%02x' % b)
        else:
            out.append(chr(b))

    out.append('"')
    return ''.join(out)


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
