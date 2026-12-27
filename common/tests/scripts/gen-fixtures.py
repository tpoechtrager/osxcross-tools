#!/usr/bin/env python3
# Writes the test data of common/ into the directory given by --out:
#
#   plist/cases/          property lists and the values that Python's
#                         plistlib reads from them (fixtures/plist_*.py, from
#                         the tests of the OSXCross compiler wrapper by way
#                         of osxcross-codesign)
#   json/cases/           JSON documents and the values that a correct
#                         reader gives (fixtures/json_cases.py, from the
#                         tests of the OSXCross compiler wrapper)
#   macho/     synthetic Mach-O files with the values that the generator used
#              (macho/manifest.txt; fixtures/macho_cases.py)
#   inflate/   deflate and zlib streams that Python's zlib or a small
#              encoder in fixtures/inflate.py wrote (manifest.txt); the
#              tests use the zlib ones
#   aar/       Apple Archive streams that a small writer makes
#              (manifest.txt)
#   aea/       AEA files of profile 0 that a small writer makes
#              (manifest.txt)
#   apfs/      APFS containers, plain and sealed, valid, damaged and with
#              features that are not read, with the listing of the valid ones
#              (manifest.txt; fixtures/apfs.py)
#   adc/       ADC streams from a small encoder in fixtures/adc.py
#              (manifest.txt)
#   xz/        xz streams written by Python's lzma and the xz tool
#              (manifest.txt)
#   colorprofile/
#              PNGs with ICC profiles and color chunks and the sRGB values of
#              their colors (manifest.txt; fixtures/colorprofile.py)
#   cpio/      cpio archives from GNU cpio, bsdtar and a small writer
#   cpiolinks/ cpio archives with hard links, with the files that cpio and
#              bsdtar extract from them (fixtures/cpiolinks.py)
#              (manifest.txt)
#   pbzx/      pbzx streams that a small writer makes (manifest.txt)
#   png/       PNG files from an encoder of its own, valid and damaged
#              (manifest.txt)
#   hfsdisk/   disks and UDIF images with an Apple partition map and an HFSX
#              volume in the third partition (fixtures/hfsdisk.py)
#   hfsplus/   HFS+ and HFSX volumes that a small writer makes, with the
#              listing of their files (fixtures/hfsplus.py)
#   jpeg/      JPEG files put together from their segments (manifest.txt)
#   lzbitmap/  LZBITMAP streams of Apple's library and hand-made ones
#              (manifest.txt)
#   lzfse/     LZFSE buffers written by hand (manifest.txt)
#   lzvn/      LZVN streams from a small encoder (manifest.txt)
#   pbzkinds/  pbz? streams of Apple Archive (zlib, LZFSE, LZ4, LZBITMAP)
#   partitions/ disks with GPT and MBR tables (sfdisk) and Apple partition
#              maps (a small writer), with the expected listing
#   scaling/   images and what a Catmull-Rom filter of its own scales them to
#              (manifest.txt; fixtures/scaling.py)
#   udif/      UDIF disk images that a small writer makes (manifest.txt)
#   xar/       XAR archives from bsdtar and a small writer (manifest.txt)
#   xardata/   XAR archives with a member in every encoding, for readData()
#   xarodd/    XAR archives with unusual tables of contents
#   xarmeta/   XAR archives with the metadata of entries: modes, owners,
#              times, links and signatures (fixtures/xarmeta.py)
#   xml/       documents and the trees that ElementTree reads (manifest.txt)
#
# Each manifest has one line per case: "<name> <format> <expect>", separated
# by tabs. 'expect' is "ok" (then <name>.out holds the data that the
# reference decoder produced) or "error".
#
# Run by tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import (aar, adc, aea, apfs, colorprofile, common,  # noqa: E402
                      cpio, cpiolinks, hfsdisk, hfsplus, inflate,
                      jpeg, lzbitmap, lzfse, lzvn, partitions,
                      pbzx, png, scaling, udif, xar, xardata,
                      xarmeta, xarodd, xml, xz)
from fixtures.json_cases import generate_json  # noqa: E402
from fixtures.macho_cases import generate_macho  # noqa: E402
from fixtures.plist_cases import generate_plist  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    out = parser.parse_args().out
    common.DATA_DIR = os.path.abspath(out)
    generate_plist()
    generate_macho(out)
    generate_json()

    for module in (aar, adc, aea, apfs, colorprofile, cpio, cpiolinks, hfsdisk,
                   hfsplus, inflate, jpeg, lzbitmap, lzfse, lzvn, partitions,
                   pbzx, png, scaling, udif, xar, xardata, xarmeta, xarodd,
                   xml, xz):
        module.write(os.path.join(out, module.__name__.split(".")[-1]))


if __name__ == "__main__":
    main()
