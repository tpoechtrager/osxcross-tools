#!/usr/bin/env python3
# Writes apfs/name-tables.cpp, the tables of apfs/names.cpp:
#
#   gen-apfs-name-tables.py UnicodeData.txt CaseFolding.txt > \
#       ../apfs/name-tables.cpp
#
# The files are those of Unicode 17.0. The hashes of APFS names on macOS 27
# match these tables, not those of Unicode 16.

import sys

# Hangul syllables are decomposed by an algorithm.
HANGUL = (0xac00, 0xd7a3)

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

// Written by scripts/gen-apfs-name-tables.py; do not edit.

#include "common/formats/image/apfs/name-tables.h"

namespace image {
namespace apfs {
'''


def readUnicodeData(path):
    assigned = []
    classes = {}
    decompositions = {}
    first = None
    with open(path, encoding='ascii') as data:
        for line in data:
            fields = line.rstrip('\n').split(';')
            code = int(fields[0], 16)
            if fields[1].endswith(', First>'):
                first = code
                continue
            if fields[1].endswith(', Last>'):
                assigned.append((first, code))
                continue
            assigned.append((code, code))
            if fields[3] != '0':
                classes[code] = int(fields[3])
            if fields[5] and not fields[5].startswith('<'):
                decompositions[code] = [int(x, 16) for x in fields[5].split()]
    return assigned, classes, decompositions


# The full case folding: statuses C and F.
def readCaseFolding(path):
    folding = {}
    with open(path, encoding='utf-8') as data:
        for line in data:
            line = line.split('#')[0].strip()
            if not line:
                continue
            code, status, mapping = [x.strip() for x in line.split(';')][:3]
            if status in ('C', 'F'):
                folding[int(code, 16)] = [int(x, 16) for x in mapping.split()]
    return folding


def expand(code, decompositions):
    if code not in decompositions:
        return [code]
    return [c for part in decompositions[code]
            for c in expand(part, decompositions)]


def mergeRanges(ranges):
    merged = []
    for first, last in sorted(ranges):
        if merged and merged[-1][1] + 1 >= first:
            merged[-1][1] = max(merged[-1][1], last)
        else:
            merged.append([first, last])
    return merged


def wrap(items):
    line = ' '
    for item in items:
        if len(line) + len(item) + 2 > 80:
            print(line)
            line = ' '
        line += ' ' + item + ','
    if line.strip():
        print(line)


# Mappings to more than one code point: an array of code points and a sorted
# array of {code, offset, length}.
def printMappings(name, mappings):
    data = []
    entries = []
    for code in sorted(mappings):
        entries.append('{0x%x, %d, %d}' % (code, len(data),
                                           len(mappings[code])))
        data.extend(mappings[code])
    print('const uint32_t Apfs%sData[] = {' % name)
    wrap('0x%x' % c for c in data)
    print('};\n')
    print('const ApfsMapping Apfs%ss[] = {' % name)
    wrap(entries)
    print('};\n')
    print('const size_t Apfs%sCount = %d;\n' % (name, len(entries)))


def main():
    assigned, classes, decompositions = readUnicodeData(sys.argv[1])
    folding = readCaseFolding(sys.argv[2])
    print(HEADER)

    printMappings('Decomposition',
                  {code: expand(code, decompositions)
                   for code in decompositions
                   if not HANGUL[0] <= code <= HANGUL[1]})
    printMappings('Folding', folding)

    ranges = []
    for code in sorted(classes):
        if ranges and ranges[-1][1] == code - 1 and ranges[-1][2] == classes[code]:
            ranges[-1][1] = code
        else:
            ranges.append([code, code, classes[code]])
    print('const ApfsClassRange ApfsClassRanges[] = {')
    wrap('{0x%x, 0x%x, %d}' % tuple(r) for r in ranges)
    print('};\n')
    print('const size_t ApfsClassRangeCount = %d;\n' % len(ranges))

    merged = mergeRanges(assigned)
    print('const ApfsRange ApfsAssignedRanges[] = {')
    wrap('{0x%x, 0x%x}' % tuple(r) for r in merged)
    print('};\n')
    print('const size_t ApfsAssignedRangeCount = %d;\n' % len(merged))
    print('} // namespace apfs\n} // namespace image')


if __name__ == '__main__':
    main()
