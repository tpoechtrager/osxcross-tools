#!/usr/bin/env python3
"""Tests of src/macho-runtime/tools/symbol-variants.py."""

import os
import re
import subprocess
import sys
import tempfile
import unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../src/macho-runtime/tools/symbol-variants.py")

# The library defines _a$UNIX2003 and _b, and imports _c$NOCANCEL, which it defines as _c.
NM = """00000000 (__TEXT,__text) external _a$UNIX2003
00000010 (__TEXT,__text) external _b
00000020 (__TEXT,__text) external _c
         (undefined) external _c$NOCANCEL
"""

# The form of Apple's SDKs: one file per library of usr/lib/system/.
TBD_V2 = """--- !tapi-tbd-v2
archs:           [ i386, x86_64 ]
exports:
  - archs:           [ x86_64 ]
    symbols:         [ '_b$UNIX2003' ]
  - archs:           [ i386 ]
    symbols:         [ _a, '_a$UNIX2003',
                       '_b$NOCANCEL' ]
...
"""

# The form of the open SDK: everything in libSystem.tbd, with targets.
TBD_V4 = """--- !tapi-tbd
tbd-version:     4
targets:         [ i386-macos, x86_64-macos ]
exports:
  - targets:         [ x86_64-macos ]
    symbols:         [ '_b$UNIX2003' ]
  - targets:         [ i386-macos, x86_64-macos ]
    symbols:         [ _a, '_a$UNIX2003',
                       '_b$NOCANCEL' ]
...
"""


class VariantsTest(unittest.TestCase):
    def stubs(self, path, tbd):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, os.path.dirname(path)))
            for name, text in ((path, tbd), ("nm", NM)):
                with open(os.path.join(d, name), "w") as f:
                    f.write(text)
            out = os.path.join(d, "out.S")
            subprocess.run([sys.executable, SCRIPT, d, "i386", os.path.join(d, "nm"), out], check=True,
                           stdout=subprocess.DEVNULL)
            with open(out) as f:
                return dict(re.findall(r'^"([^"]+)":\n  jmp       "([^"]+)"', f.read(), re.M))

    def test_names(self):
        want = {"_a": "_a$UNIX2003", "_b$NOCANCEL": "_b", "_c$NOCANCEL": "_c"}
        for path, tbd in (("usr/lib/system/libsystem_c.tbd", TBD_V2), ("usr/lib/libSystem.tbd", TBD_V4)):
            self.assertEqual(self.stubs(path, tbd), want, path)


unittest.main()
