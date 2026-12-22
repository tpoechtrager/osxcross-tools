#!/usr/bin/env python3
# symbolize-offline.py <binary> <llvm-symbolizer> < report: symbolize the frames of <binary> in an ASan report that
# the Mac printed without line numbers (atos cannot attach to the process over ssh). The program is the same one
# that the emulator runs, so the frames are those that atos or llvm-symbolizer give for it.
import re, subprocess, sys

binary, tool = sys.argv[1], sys.argv[2]
name = binary.rsplit('/', 1)[-1]
pat = re.compile(r'^(\s*#\d+ 0x[0-9a-f]+) in (\S+?)\+0x[0-9a-f]+ \(%s:[a-z0-9_]+\+(0x[0-9a-f]+)\)$' % re.escape(name))
summary = re.compile(r'^(SUMMARY: AddressSanitizer: \S+) \(%s:[a-z0-9_]+\+(0x[0-9a-f]+)\) in (\S+?)\+0x[0-9a-f]+$' % re.escape(name))


def sym(addr):
    r = subprocess.run([tool, '--obj=' + binary, '--demangle', addr], capture_output=True, text=True).stdout.split('\n')
    return r[0], r[1]


for line in sys.stdin.read().splitlines():
    m = pat.match(line)
    if m:
        f, loc = sym(m.group(3))
        if f and not f.startswith('??'):
            line = ('%s in %s %s' % (m.group(1), f, '' if loc.startswith('??') else loc)).rstrip()
    m = summary.match(line)
    if m:
        f, loc = sym(m.group(2))
        if f and not f.startswith('??') and not loc.startswith('??'):
            line = '%s %s in %s' % (m.group(1), loc, f)
    print(line)
