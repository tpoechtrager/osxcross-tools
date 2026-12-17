#!/usr/bin/env python3
# Writes the test data of xc-sdk-gen into the directory given by --out:
#
#   xz/        xz streams written by Python's lzma and the xz tool
#              (manifest.txt)
#
# Each manifest has one line per case: "<name> <format> <expect>", separated
# by tabs. 'expect' is "ok" (then <name>.out holds the data that the
# reference decoder produced) or "error". Run by tests/Makefile. Python 3.4
# or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import xz  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    xz.write(os.path.join(args.out, "xz"))


main()
