#!/usr/bin/env python3
# normalize.py: reduce an AddressSanitizer report of GCC's libasan on stdin to the lines that are the same on every
# host: the error line, the access, the location of the block and the summary kind. Addresses, process ids,
# frames and shadow bytes are dropped (frames name other modules on the Mac: start in dyld, here start_dyn in libSystem).
import re, sys

keep = re.compile(r'^(==\d+==)?(ERROR: AddressSanitizer|(READ|WRITE) of size|\S+ is located|allocated by thread|freed by thread|SUMMARY: AddressSanitizer|ABORTING)|^AddressSanitizer:DEADLYSIGNAL')
out = []
for line in sys.stdin.read().splitlines():
    if not keep.match(line.strip()):
        continue
    line = re.sub(r'^==\d+==', '==PID==', line)
    line = re.sub(r'\b0x[0-9a-f]+\b', '0xADDR', line)
    line = re.sub(r'^(SUMMARY: AddressSanitizer: \S+).*', r'\1', line)   # the Mac symbolizes the location, the emulator has no atos
    line = re.sub(r'\+0xADDR', '', line)
    line = re.sub(r'(pc|bp|sp) 0xADDR', r'\1 ADDR', line)
    line = re.sub(r"defined in '[^']*/([^/':]+)(:[^']*)?'", r"defined in '\1\2'", line)   # the directory of the sources
    out.append(line)
print('\n'.join(out))
