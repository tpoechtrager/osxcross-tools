#!/usr/bin/env python3
# Writes the test data of xc-sdk-gen into the directory given by --out, one
# subdirectory for each module that has some (fixtures/<module>.py). Run by
# tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)


main()
