#!/usr/bin/env python3
# Repairs what 7z leaves wrong in the files that it extracted from a disk
# image, so that gen_sdk_package.sh sees the volume as it is (see
# reference-dmg.sh):
#
#  - 7z writes an empty file for a hard link; the content is in the file
#    "[HFS+ Private Data]/iNode<N>". The numbers come from the listing of
#    "image-tool ls" on the standard input; the content is 7z's own.
#  - 7z does not write some symbolic links ("Dangerous link ... was ignored :
#    <path> : <target>" in its log, which has the target) and writes an
#    empty file instead; the link is made from the log.
#  - 7z puts the directory that it extracts to in front of absolute targets
#    of symbolic links; it is removed.
#
# Usage: image-tool ls image.dmg | fix-extracted.py <dir> <7z log>

import os
import shutil
import sys


def main():
    root = os.path.abspath(sys.argv[1])
    log = sys.argv[2]
    volume = os.listdir(root)[0]
    base = os.path.join(root, volume)

    # Symbolic links that 7z refused.
    refused = 0
    with open(log, "rb") as f:
        for line in f.read().decode("utf-8", "surrogateescape").split("\n"):
            if not line.startswith("ERROR: Dangerous link"):
                continue
            path, target = line.split(" : ")[1:3]
            path = os.path.join(root, path)
            if os.path.lexists(path):
                os.remove(path)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            os.symlink(target, path)
            refused += 1

    # Absolute targets.
    rewritten = 0
    for here, dirs, files in os.walk(base):
        for name in dirs + files:
            path = os.path.join(here, name)
            if os.path.islink(path):
                target = os.readlink(path)
                if target.startswith(root + "/"):
                    os.remove(path)
                    os.symlink(target[len(root):], path)
                    rewritten += 1

    # Hard links.
    inodes = os.path.join(base, "[HFS+ Private Data]")
    fixed = 0
    missing = 0
    for line in sys.stdin.buffer.read().decode("utf-8",
                                               "surrogateescape").split("\n"):
        f = line.split("\t")
        if len(f) < 9 or f[7] == "0" or f[1] != "file":
            continue
        # 7z writes ':' of a name as '_'.
        path = os.path.join(base, f[0].replace(":", "_"))
        source = os.path.join(inodes, "iNode" + f[7])
        if not os.path.isfile(path):
            continue
        if not os.path.isfile(source):
            missing += 1
            continue
        mode = os.stat(path).st_mode
        os.chmod(path, 0o644)
        shutil.copyfile(source, path)
        os.chmod(path, mode)
        fixed += 1
    print("fixed: %d hard links (%d missing), %d refused links, "
          "%d absolute links" % (fixed, missing, refused, rewritten))
    # The private directory is not part of the volume.
    shutil.rmtree(inodes, ignore_errors=True)


main()
