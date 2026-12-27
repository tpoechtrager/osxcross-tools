#!/usr/bin/env python3
# Writes hfs-name-tables.cpp, the tables of hfs-names.cpp:
#
#   make-hfs-name-tables.py > ../hfs-name-tables.cpp
#
# The decompositions and combining classes are those of Unicode 3.2, which
# Python keeps as unicodedata.ucd_3_2_0 (TN1150 names that version). The case
# folding of HFS+ is an old table of Apple's. The ranges below were measured
# on macOS 27: the order of the catalog of one file for each character of the
# BMP, and which names collide.

import unicodedata

UCD = unicodedata.ucd_3_2_0

# First code point-last code point+delta/step.
FOLD = """0041-005a+32/1 00c6-00c6+32/1 00d0-00d0+32/1 00d8-00d8+32/1
00de-00de+32/1 0110-0110+1/1 0126-0126+1/1 0132-0132+1/1 013f-0141+1/2
014a-014a+1/1 0152-0152+1/1 0166-0166+1/1 0181-0181+210/1 0182-0184+1/2
0186-0186+206/1 0187-0187+1/1 0189-018a+205/1 018b-018b+1/1 018e-018e+79/1
018f-018f+202/1 0190-0190+203/1 0191-0191+1/1 0193-0193+205/1
0194-0194+207/1 0196-0196+211/1 0197-0197+209/1 0198-0198+1/1
019c-019c+211/1 019d-019d+213/1 019f-019f+214/1 01a2-01a4+1/2 01a7-01a7+1/1
01a9-01a9+218/1 01ac-01ac+1/1 01ae-01ae+218/1 01b1-01b2+217/1 01b3-01b5+1/2
01b7-01b7+219/1 01b8-01b8+1/1 01bc-01bc+1/1 01c4-01c4+2/1 01c7-01c7+2/1
01ca-01ca+2/1 01e4-01e4+1/1 01f1-01f1+2/1 0391-03a1+32/1 03a3-03a9+32/1
03e2-03ee+1/2 0402-0404+80/2 0405-0406+80/1 0408-040b+80/1 040f-040f+80/1
0410-0418+32/1 041a-042f+32/1 0460-0474+1/2 0478-0480+1/2 0490-04be+1/2
04c3-04c3+1/1 04c7-04c7+1/1 04cb-04cb+1/1 0531-0556+48/1 10a0-10c5+48/1
2160-216f+16/1 ff21-ff3a+32/1"""

# macOS does not decompose these ranges, and no supplementary character.
KEPT = [(0x2000, 0x2fff), (0xf900, 0xfaff), (0x10000, 0x10ffff)]
# Hangul syllables are decomposed by an algorithm.
HANGUL = (0xac00, 0xd7a3)


def isKept(code):
    return any(first <= code <= last for first, last in KEPT)


def decompositions():
    # macOS does not decompose characters outside of the BMP: HFS+ of macOS 27
    # stores U+1D15E as it is and tells it apart from U+1D157 U+1D165.
    for code in range(0x10000):
        if isKept(code) or HANGUL[0] <= code <= HANGUL[1]:
            continue
        if 0xd800 <= code < 0xe000:
            continue
        text = UCD.normalize('NFD', chr(code))
        if text != chr(code):
            yield code, [ord(c) for c in text]


def classRanges():
    ranges = []
    for code in range(0x110000):
        value = UCD.combining(chr(code))
        if not value:
            continue
        if ranges and ranges[-1][1] == code - 1 and ranges[-1][2] == value:
            ranges[-1][1] = code
        else:
            ranges.append([code, code, value])
    return ranges


def foldRanges():
    for item in FOLD.split():
        head, step = item.split('/')
        span, delta = head.split('+')
        first, last = span.split('-')
        yield int(first, 16), int(last, 16), int(delta), int(step)


def wrap(items):
    line = ' '
    for item in items:
        if len(line) + len(item) + 2 > 80:
            print(line)
            line = ' '
        line += ' ' + item + ','
    if line.strip():
        print(line)


HEADER = '''\
/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// Written by scripts/make-hfs-name-tables.py; do not edit.

#include "common/formats/image/hfs-name-tables.h"

namespace image {
'''


def main():
    print(HEADER)
    data = []
    entries = []
    for code, parts in decompositions():
        entries.append('{0x%04x, %d, %d}' % (code, len(data), len(parts)))
        data.extend(parts)
    print('const uint16_t HfsDecomposedUnits[] = {')
    wrap('0x%04x' % unit for unit in data)
    print('};\n')
    print('const HfsDecomposition HfsDecompositions[] = {')
    wrap(entries)
    print('};\n')
    print('const size_t HfsDecompositionCount = %d;\n' % len(entries))
    ranges = classRanges()
    print('const HfsClassRange HfsClassRanges[] = {')
    wrap('{0x%04x, 0x%04x, %d}' % tuple(r) for r in ranges)
    print('};\n')
    print('const size_t HfsClassRangeCount = %d;\n' % len(ranges))
    folds = list(foldRanges())
    print('const HfsFoldRange HfsFoldRanges[] = {')
    wrap('{0x%04x, 0x%04x, %d, %d}' % f for f in folds)
    print('};\n')
    print('const size_t HfsFoldRangeCount = %d;\n' % len(folds))
    print('} // namespace image')


main()
