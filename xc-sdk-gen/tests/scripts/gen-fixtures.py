#!/usr/bin/env python3
# Writes the test data of xc-sdk-gen into the directory given by --out:
#
#   aeaxcode/  .aea files with made-up Xcodes and what their SDK tarballs
#              must contain (fixtures/aeaxcode.py)
#   clt/       disk images of Command Line Tools with made-up packages
#              (fixtures/clt.py)
#   pbzx/      pbzx streams that a small writer makes (manifest.txt)
#   xip/       made-up Xcode .xip files and what their SDK tarballs must
#              contain (fixtures/xip.py)
#   installer/ disk images with the installer of Xcode 4 for Lion
#              (fixtures/installer.py)
#   oldxcode/  disk images of Xcode 1 and 2 with SDK packages that are
#              bundles (fixtures/oldxcode.py)
#   dmg/       made-up Xcodes in disk images, with what their tarballs must
#              contain (fixtures/dmg.py)
#   xar/       XAR archives from bsdtar and a small writer (manifest.txt)
#
# The fixture modules of the formats (aar, aea, hfsplus, udif, xar, ...) are
# in common/tests/scripts/fixtures/; the data of the format tests is written
# by common/tests/scripts/gen-fixtures.py.
#
# Each manifest has one line per case: "<name> <format> <expect>", separated
# by tabs. 'expect' is "ok" (then <name>.out holds the data that the
# reference decoder produced) or "error". Run by tests/Makefile. Python 3.4
# or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import (aeaxcode, clt, dmg, installer, oldxcode, pbzx, xar,  # noqa: E402
                      xip)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    aeaxcode.write(os.path.join(args.out, "aeaxcode"))
    dmg.write(os.path.join(args.out, "dmg"))
    clt.write(os.path.join(args.out, "clt"))
    installer.write(os.path.join(args.out, "installer"))
    oldxcode.write(os.path.join(args.out, "oldxcode"))
    pbzx.write(os.path.join(args.out, "pbzx"))
    xar.write(os.path.join(args.out, "xar"))
    xip.write(os.path.join(args.out, "xip"))


main()
