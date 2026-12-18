#!/usr/bin/env python3
# Compares what imgtool/obj/image-tool reads from a .dmg with 7z: every
# partition that 7z writes as a file (7z x -tdmg) must have the bytes of the
# partition of the same size and number order that image-tool dumps. Prints
# one line for each partition and exits with 1 on a difference.
#
# Usage: compare-udif.py <image-tool> <image.dmg> <scratch dir>

import hashlib
import os
import shutil
import subprocess
import sys


def sha1_of_file(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        while True:
            block = f.read(1 << 20)
            if not block:
                return h.hexdigest()
            h.update(block)


def main():
    tool, image, scratch = sys.argv[1:4]
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    subprocess.run(["7z", "x", "-tdmg", "-y", "-o" + scratch, image],
                   stdout=subprocess.DEVNULL, check=True)
    ours = subprocess.run([tool, "info", image], stdout=subprocess.PIPE,
                          check=True).stdout.decode()
    parts = []
    for line in ours.splitlines():
        if line.startswith("partition "):
            index = int(line.split()[1].rstrip(":"))
            size = int(line.split("size ")[1])
            parts.append((index, size))
    # 7z names the files by the table number (0.ddm, 1.free, ...), and its
    # tables include the driver descriptor and the free space that
    # image-tool does not list as partitions: match by size and order.
    files = sorted(os.listdir(scratch), key=lambda n: int(n.split(".")[0]))
    by_size = {}
    for name in files:
        by_size.setdefault(os.path.getsize(os.path.join(scratch, name)),
                           []).append(name)
    failed = False
    for index, size in parts:
        names = by_size.get(size)
        if not names:
            print("partition %d (%d bytes): no file of 7z with this size" %
                  (index, size))
            failed = True
            continue
        name = names.pop(0)
        h = hashlib.sha1()
        p = subprocess.Popen([tool, "dump", image, str(index)],
                             stdout=subprocess.PIPE)
        while True:
            block = p.stdout.read(1 << 20)
            if not block:
                break
            h.update(block)
        if p.wait() != 0:
            print("partition %d: image-tool failed" % index)
            failed = True
            continue
        same = h.hexdigest() == sha1_of_file(os.path.join(scratch, name))
        print("partition %d (%d bytes) = 7z %s: %s" %
              (index, size, name, "same" if same else "DIFFERENT"))
        failed = failed or not same
    shutil.rmtree(scratch, ignore_errors=True)
    sys.exit(1 if failed else 0)


main()
