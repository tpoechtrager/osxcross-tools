#!/usr/bin/env python3
# Writes the test data of xcodebuild into the directory given by --out:
#
#   json/cases/           JSON documents and the values that a correct
#                         reader gives (fixtures/json_cases.py, from the
#                         tests of the OSXCross compiler wrapper)
#   plist/cases/          property lists and the values that Python's
#                         plistlib reads from them (fixtures/plist_*.py, from
#                         the tests of the OSXCross compiler wrapper by way
#                         of osxcross-codesign)
#
# Run by tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import common  # noqa: E402
from fixtures.json_cases import generate_json  # noqa: E402
from fixtures.plist_cases import generate_plist  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    out = parser.parse_args().out
    common.DATA_DIR = os.path.abspath(out)
    generate_json()
    generate_plist()


if __name__ == "__main__":
    main()
