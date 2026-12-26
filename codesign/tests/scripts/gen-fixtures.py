#!/usr/bin/env python3
# Writes the test data of codesign into the directory given by --out:
#
#   macho/<name>          synthetic Mach-O files (fixtures/macho_cases.py in
#                         ../../../common/tests/scripts/)
#   macho/manifest.txt    one line per file: "<name> key=value ...", with
#                         the values that the generator used, for the tests
#                         to compare with what codesign reads
#   dmg/<name>            synthetic disk images (fixtures/dmg.py)
#
# Run by tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import common, dmg, macho_cases  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    out = parser.parse_args().out
    common.DATA_DIR = os.path.abspath(out)
    macho_cases.generate_macho(out)

    # small.dmg and mid.dmg are the images that Apple's codesign signed for
    # the expected values of tests/program/dmg.cpp. offset.dmg has the
    # offset of a signature without its length.
    for name, args in (("small.dmg", dict(size=5000)),
                       ("mid.dmg", dict(size=100000)),
                       ("offset.dmg", dict(size=5000,
                                           signature_offset=1000))):
        common.write_file(os.path.join(out, "dmg", name), dmg.build(**args))

    # Signed by Apple's codesign for the expected values of
    # tests/program/dmg.cpp. two.dmg has the two key blobs of an image with
    # a certificate.
    for name, args in (("encrypted.dmg", dict(size=5000)),
                       ("two.dmg", dict(size=100000,
                                        blobs=((2, 564), (1, 616))))):
        common.write_file(os.path.join(out, "dmg", name),
                          dmg.build_encrypted(**args))


if __name__ == "__main__":
    main()
