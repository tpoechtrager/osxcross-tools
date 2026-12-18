#!/usr/bin/env python3
# Writes the test data of xc-sdk-gen into the directory given by --out:
#
#   inflate/   deflate and zlib streams that Python's zlib or a small
#              encoder in fixtures/inflate.py wrote (manifest.txt)
#   aar/       Apple Archive streams that a small writer makes
#              (manifest.txt)
#   aea/       AEA files of profile 0 that a small writer makes
#              (manifest.txt)
#   aeaxcode/  .aea files with made-up Xcodes and what their SDK tarballs
#              must contain (fixtures/aeaxcode.py)
#   clt/       disk images of Command Line Tools with made-up packages
#              (fixtures/clt.py)
#   adc/       ADC streams from a small encoder in fixtures/adc.py
#              (manifest.txt)
#   bzip2/     bzip2 streams from Python's bz2 and the bzip2 tool
#              (manifest.txt)
#   xz/        xz streams written by Python's lzma and the xz tool
#              (manifest.txt)
#   cpio/      cpio archives from GNU cpio, bsdtar and a small writer
#              (manifest.txt)
#   pbzx/      pbzx streams that a small writer makes (manifest.txt)
#   xip/       made-up Xcode .xip files and what their SDK tarballs must
#              contain (fixtures/xip.py)
#   dmg/       made-up Xcodes in disk images, with what their tarballs must
#              contain (fixtures/dmg.py)
#   hfsplus/   HFS+ and HFSX volumes that a small writer makes, with the
#              listing of their files (fixtures/hfsplus.py)
#   partitions/ disks with GPT and MBR tables (sfdisk) and Apple partition
#              maps (a small writer), with the expected listing
#   udif/      UDIF disk images that a small writer makes (manifest.txt)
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

from fixtures import (adc, bzip2, cpio, dmg, hfsplus,  # noqa: E402
                      inflate, partitions, pbzx, udif, xar, xip, xml, xz)
from fixtures import aar, aea, aeaxcode, clt, xarodd  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    aar.write(os.path.join(args.out, "aar"))
    adc.write(os.path.join(args.out, "adc"))
    aea.write(os.path.join(args.out, "aea"))
    aeaxcode.write(os.path.join(args.out, "aeaxcode"))
    bzip2.write(os.path.join(args.out, "bzip2"))
    dmg.write(os.path.join(args.out, "dmg"))
    hfsplus.write(os.path.join(args.out, "hfsplus"))
    inflate.write(os.path.join(args.out, "inflate"))
    clt.write(os.path.join(args.out, "clt"))
    cpio.write(os.path.join(args.out, "cpio"))
    pbzx.write(os.path.join(args.out, "pbzx"))
    partitions.write(os.path.join(args.out, "partitions"))
    udif.write(os.path.join(args.out, "udif"))
    xar.write(os.path.join(args.out, "xar"))
    xarodd.write(os.path.join(args.out, "xarodd"))
    xip.write(os.path.join(args.out, "xip"))
    xml.write(os.path.join(args.out, "xml"))
    xz.write(os.path.join(args.out, "xz"))


main()
