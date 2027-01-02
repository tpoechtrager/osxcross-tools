#!/usr/bin/env python3
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# check-deps.py <SDK> <dependency file>...: fails if a file that was compiled has a GPL notice (the LGPL is fine).
# Excepted are the two files that Bison generated, whose notice lifts the GPL for its output, and the headers of the
# SDK, which every program for macOS compiles against (Security has headers from NSS that name MPL, GPL and LGPL).
import os
import re
import sys

BISON = {"NSPredicateParser.tab.c", "NSPredicateParser.tab.h"}
NOTICE = re.compile(rb"GNU General Public|SPDX-License-Identifier: *GPL")

sdk = os.path.realpath(sys.argv[1]) + os.sep
files = set()
for dep in sys.argv[2:]:
    with open(dep, encoding="utf-8", errors="surrogateescape") as f:
        text = f.read().replace("\\\n", " ")
    # "object: file file ...", with spaces in names escaped by a backslash.
    names = text.split(": ", 1)[1]
    files.update(n.replace("\\ ", " ") for n in re.split(r"(?<!\\)\s+", names) if n)

bad = []
for name in sorted(files):
    if os.path.realpath(name).startswith(sdk):
        continue
    with open(name, "rb") as f:
        text = f.read()
    if NOTICE.search(text) and not (os.path.basename(name) in BISON and b"special exception" in text):
        bad.append(name)

if not files or bad:
    for name in bad:
        print("check-deps.py: compiled file with a GPL notice: " + name, file=sys.stderr)
    sys.exit("check-deps.py: " + ("GPL files were compiled" if bad else "no dependencies to check"))
