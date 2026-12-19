#!/usr/bin/env python3
# Writes the test data of xc-unpack into the directory given by --out. A case
# is a file <name>.in and the expectations that Python computes from the
# model of the files that went into it (never from the tool):
#
#   <name>.ls    the output of "ls"
#   <name>.lss   the output of "ls -s"
#   <name>.cat   one line for each entry: path, the kind (file, dir, symlink)
#                and the size and the SHA-256 of what "cat" must write, or the
#                target of the link
#   <name>.raw   what "cat" writes without a path, for the formats that
#                have it (the decoded stream, the data fork)
#
# Run by tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import unpack  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    unpack.write(parser.parse_args().out)


main()
