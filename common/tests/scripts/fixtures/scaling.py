# Test data for scaleDown() of image/bitmap-ops: 16-bit images of random
# pixels, scaled with a Catmull-Rom filter that is written here on its own, in
# floating point.
#
# A case is "<width> <height> <channels> <new width> <new height>\n" and the
# samples, 16-bit big-endian; the output is the samples of the result.

import math
import random
import struct

from . import common


def cubic(x):
    x = abs(x)
    if x <= 1:
        return 1.5 * x ** 3 - 2.5 * x ** 2 + 1
    if x < 2:
        return -0.5 * x ** 3 + 2.5 * x ** 2 - 4 * x + 2
    return 0.0


def resize(line, size):
    """line: a list of premultiplied pixels."""
    ratio = len(line) / size
    out = []
    for i in range(size):
        center = (i + 0.5) * ratio - 0.5
        total = [0.0] * len(line[0])
        weights = 0.0
        for j in range(math.floor(center - 2 * ratio),
                       math.ceil(center + 2 * ratio) + 1):
            weight = cubic((j - center) / ratio)
            pixel = line[min(max(j, 0), len(line) - 1)]
            total = [t + weight * v for t, v in zip(total, pixel)]
            weights += weight
        out.append([t / weights for t in total])
    return out


def clip(v):
    return min(max(v, 0.0), 1.0)


def case(seed, width, height, channels, new_width, new_height):
    rnd = random.Random(seed)
    image = [[[rnd.randrange(65536) for _ in range(channels - 1)] +
              [rnd.choice((0, 65535, rnd.randrange(65536)))]
              for _ in range(width)] for _ in range(height)]
    # Transparent corners, so that whole output pixels have alpha 0.
    for y in range(height // 2):
        for x in range(width // 2):
            image[y][x][-1] = 0
    premultiplied = [[[v / 65535 * p[-1] / 65535 for v in p[:-1]] +
                      [p[-1] / 65535] for p in row] for row in image]
    vertical = [resize(list(column), new_height)
                for column in zip(*premultiplied)]
    result = [resize(list(row), new_width) for row in zip(*vertical)]
    data = b"%d %d %d %d %d\n" % (width, height, channels, new_width,
                                  new_height)
    for row in image:
        for pixel in row:
            data += struct.pack(">%dH" % channels, *pixel)
    out = b""
    for row in result:
        for pixel in row:
            alpha = clip(pixel[-1])
            # Alpha near 0 makes the color meaningless; such pixels are not
            # compared (the flag before each pixel).
            out += struct.pack(">B", alpha > 0.02)
            values = [clip(v / alpha) if alpha > 0 else 0 for v in pixel[:-1]]
            out += struct.pack(">%dH" % channels,
                               *[int(v * 65535 + 0.5)
                                 for v in values + [alpha]])
    return data, out


def write(directory):
    m = common.Manifest(directory)
    sizes = ((8, 8, 4, 4, 4), (16, 9, 4, 5, 3), (31, 17, 2, 7, 11),
             (12, 12, 4, 12, 5), (40, 2, 4, 3, 1), (64, 64, 4, 9, 9))
    for i, (width, height, channels, new_width, new_height) in enumerate(sizes):
        data, out = case(i, width, height, channels, new_width, new_height)
        m.add("%dx%d-c%d-to-%dx%d" % (width, height, channels, new_width,
                                      new_height), "scale", data, out)
    m.close()
