#!/usr/bin/env python3
# Writes the test data of notarytool into the directory given by --out:
#
#   macho/<name>          synthetic Mach-O files (fixtures/macho_cases.py in
#                         ../../../common/tests/scripts/)
#   macho/manifest.txt    one line per file with the values that the
#                         generator used
#
# Run by tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "common", "tests",
                                "scripts"))

from fixtures import common, macho_cases  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    out = parser.parse_args().out
    common.DATA_DIR = os.path.abspath(out)
    macho_cases.generate_macho(out)


if __name__ == "__main__":
    main()
