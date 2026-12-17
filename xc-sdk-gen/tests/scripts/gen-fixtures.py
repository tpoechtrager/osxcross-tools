#!/usr/bin/env python3
# Writes the test data of xc-sdk-gen into the directory given by --out:
#
#   inflate/   deflate and zlib streams that Python's zlib or a small
#              encoder in fixtures/inflate.py wrote (manifest.txt)
#   xz/        xz streams written by Python's lzma and the xz tool
#              (manifest.txt)
#   cpio/      cpio archives from GNU cpio, bsdtar and a small writer
#              (manifest.txt)
#   pbzx/      pbzx streams that a small writer makes (manifest.txt)
#   xip/       made-up Xcode .xip files and what their SDK tarballs must
#              contain (fixtures/xip.py)
#   xar/       XAR archives from bsdtar and a small writer (manifest.txt)
#   xml/       documents and the trees that ElementTree reads (manifest.txt)
#
# Each manifest has one line per case: "<name> <format> <expect>", separated
# by tabs. 'expect' is "ok" (then <name>.out holds the data that the
# reference decoder produced) or "error". Run by tests/Makefile. Python 3.4
# or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import cpio, inflate, pbzx, xar, xip, xml, xz  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    inflate.write(os.path.join(args.out, "inflate"))
    cpio.write(os.path.join(args.out, "cpio"))
    pbzx.write(os.path.join(args.out, "pbzx"))
    xar.write(os.path.join(args.out, "xar"))
    xip.write(os.path.join(args.out, "xip"))
    xml.write(os.path.join(args.out, "xml"))
    xz.write(os.path.join(args.out, "xz"))


main()
