#!/usr/bin/env python3
# Prints the signing time of a signature with a certificate as seconds
# since 1970, for SOURCE_DATE_EPOCH:
#
#   signing-time.py FILE_OR_BUNDLE
#
# For a bundle, the main executable (CFBundleExecutable), or
# _CodeSignature/CodeSignature of a bundle without one. The time is the
# signingTime attribute (1.2.840.113549.1.9.5, RFC 5652, 11.3) of the CMS
# signature, found by its encoding as Apple's codesign writes it. Fails if
# the file has none or several different ones (one per architecture).

import calendar
import os
import plistlib
import re
import sys
import time

ATTRIBUTE = re.compile(rb"\x06\x09\x2a\x86\x48\x86\xf7\x0d\x01\x09\x05"
                       rb"\x31\x0f\x17\x0d(\d{12})Z")


def executable(path):
    if os.path.isfile(path):
        return path
    for info, base in ((os.path.join(path, "Contents", "Info.plist"),
                        os.path.join(path, "Contents", "MacOS")),
                       (os.path.join(path, "Versions", "Current",
                                     "Resources", "Info.plist"),
                        os.path.join(path, "Versions", "Current")),
                       (os.path.join(path, "Info.plist"), path)):
        if os.path.isfile(info):
            with open(info, "rb") as f:
                name = plistlib.load(f).get("CFBundleExecutable", "")
            if name and os.path.isfile(os.path.join(base, name)):
                return os.path.join(base, name)
            content = os.path.dirname(info)
            if content.endswith("Resources"):
                content = os.path.dirname(content)
            return os.path.join(content, "_CodeSignature", "CodeSignature")
    sys.exit("signing-time.py: no executable in " + path)


def main():
    with open(executable(sys.argv[1]), "rb") as f:
        times = set(ATTRIBUTE.findall(f.read()))
    if len(times) != 1:
        sys.exit("signing-time.py: %d signing times in %s"
                 % (len(times), sys.argv[1]))
    print(calendar.timegm(time.strptime(times.pop().decode(),
                                        "%y%m%d%H%M%S")))


if __name__ == "__main__":
    main()
