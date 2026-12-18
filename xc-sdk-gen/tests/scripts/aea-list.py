#!/usr/bin/env python3
# Lists the segments of an .aea file with the reader in fixtures/aea.py,
# which is separate from the C++ reader, and optionally decodes them and
# checks the SHA-256 of each:
#
#   aea-list.py [--verify] file.aea
#
# Prints the info line, then offset, stored size, size, start, raw and the
# SHA-256 of every segment, and a summary line.

import argparse
import mmap
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import aea  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--verify", action="store_true")
    parser.add_argument("file")
    args = parser.parse_args()
    with open(args.file, "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    info, segments = aea.parse(data)
    print("info", info["payload"], info["container"], info["segment"],
          info["per"])
    bad = 0
    for s in segments:
        print(s["offset"], s["stored"], s["size"], s["start"],
              1 if s["raw"] else 0, s["sha"].hex())
        if args.verify:
            plain = aea.decode(data, s)
            if plain is None:
                bad += 1
    print("segments", len(segments), "raw",
          sum(1 for s in segments if s["raw"]), "bad", bad)
    sys.exit(1 if bad else 0)


main()
