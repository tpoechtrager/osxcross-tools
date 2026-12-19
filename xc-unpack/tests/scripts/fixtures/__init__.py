# The format fixtures (aar, aea, cpio, hfsplus, hfsdisk, pbzx, udif, ...) and
# their helpers are in common/tests/scripts/fixtures/, which this package
# searches after its own directory.

import os

__path__.append(os.path.join(
    os.path.dirname(os.path.abspath(__file__)),
    *([os.pardir] * 4 + ['common', 'tests', 'scripts', 'fixtures'])))
