#!/usr/bin/env python3
# Lists the entries of an Apple Archive stream with the reader in
# fixtures/aar.py, which is separate from the C++ reader. The stream is a
# file, for example the payload of an .aea written by tests/scripts/aea-list.py
# or a part of it:
#
#   aar-list.py stream.aar
#
# Prints one line per entry as in the fixtures, and a summary.

import mmap
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import aar  # noqa: E402


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: aar-list.py stream.aar")
    with open(sys.argv[1], "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    entries, end = aar.parse(data)
    for line in aar.listing(data).decode("utf-8").splitlines()[:-1]:
        print(line)
    print("entries", len(entries), "end", end)


main()
