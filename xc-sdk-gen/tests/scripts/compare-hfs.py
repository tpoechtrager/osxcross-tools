#!/usr/bin/env python3
# Compares the files of the HFS+ volume of a .dmg as imgtool/obj/image-tool
# reads them with what 7z extracts: the set of paths, the type of each entry,
# the targets of symbolic links, the SHA-1 of the content of files and the
# permission bits (mode & 0o777, not of symbolic links, which Linux always
# makes 0777). 7z shows the directory of the inodes as "[HFS+ Private Data]";
# the reader does not list it. Prints the differences and exits with 1 if
# there are any.
#
# Usage: compare-hfs.py <image-tool> <image.dmg> <scratch dir>

import hashlib
import os
import shutil
import stat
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


def scan(root):
    entries = {}
    for base, dirs, files in os.walk(root):
        for name in dirs + files:
            path = os.path.join(base, name)
            rel = os.path.relpath(path, root)
            st = os.lstat(path)
            if stat.S_ISLNK(st.st_mode):
                entries[rel] = ("symlink", os.readlink(path), 0)
            elif stat.S_ISDIR(st.st_mode):
                entries[rel] = ("dir", "", stat.S_IMODE(st.st_mode) & 0o777)
            elif stat.S_ISREG(st.st_mode):
                entries[rel] = ("file", sha1_of_file(path),
                                stat.S_IMODE(st.st_mode) & 0o777)
            else:
                entries[rel] = ("other", "", 0)
    return entries


def main():
    tool, image, scratch = sys.argv[1:4]
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    # 7z applies the umask to the modes of the files.
    x = subprocess.run(["7z", "x", "-snl", "-snld", "-y", "-o" + scratch,
                        image], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, preexec_fn=lambda: os.umask(0))
    # 7z refuses some symbolic links ("dangerous link via another link") and
    # exits with 2; they are left out of the comparison.
    skipped = set()
    for line in (x.stdout + x.stderr).decode("utf-8", "replace").splitlines():
        if line.startswith("ERROR: Dangerous link"):
            skipped.add(line.split(" : ")[1].split("/", 1)[1])
        elif line.startswith("ERROR") and x.returncode != 0:
            print("7z: " + line)
    if x.returncode not in (0, 2):
        print("7z failed with status %d" % x.returncode)
        sys.exit(1)
    # 7z writes the volume as a directory with the name of the volume.
    top = [n for n in os.listdir(scratch)]
    if len(top) != 1:
        print("7z wrote %d top level entries: %s" % (len(top), top[:5]))
        sys.exit(1)
    reference = scan(os.path.join(scratch, top[0]))
    # 7z puts the directory that it extracts to in front of absolute targets.
    prefix = scratch
    for path, value in list(reference.items()):
        if value[0] == "symlink" and value[1].startswith(prefix):
            reference[path] = (value[0], value[1][len(prefix):], value[2])
    # 7z gives this directory the mode 0755; the volume has 01555.
    for path in list(reference):
        if path.startswith(".HFS+ Private Directory Data"):
            reference.pop(path)
    # 7z does not resolve hard links: it writes an empty file for each and
    # lists the inodes in the directory "[HFS+ Private Data]".
    inodes = {}
    for path in list(reference):
        if path == "[HFS+ Private Data]":
            reference.pop(path)
        elif path.startswith("[HFS+ Private Data]/"):
            inodes[path.split("iNode")[1]] = reference.pop(path)
    p = subprocess.run([tool, "ls", image, "-s"], stdout=subprocess.PIPE,
                       check=False)
    ours = {}
    errors = 0
    # Names can contain \r (Icon\r), so only \n ends a line.
    for line in p.stdout.decode("utf-8", "surrogateescape").split("\n"):
        if not line:
            continue
        f = line.split("\t")
        path, kind, mode, extra = f[0], f[1], int(f[2], 8), f[9]
        if extra.startswith("ERROR"):
            errors += 1
            print("image-tool: %s: %s" % (path, extra))
        # 7z writes ':' as '_' and merges the repeated '/' of link targets.
        path = path.replace(":", "_")
        if f[7] != "0" and f[7] in inodes and path in reference:
            # The content of the inode, with the mode of the link.
            link = reference[path]
            reference[path] = (link[0], inodes[f[7]][1], int(f[2], 8) & 0o777)
        if kind == "symlink":
            while "//" in extra:
                extra = extra.replace("//", "/")
        if path.startswith(".HFS+ Private Directory Data"):
            continue
        ours[path] = (kind, extra if kind in ("symlink", "file") else "",
                      0 if kind == "symlink" else mode & 0o777)
    for path in skipped:
        ours.pop(path, None)
        reference.pop(path, None)
    # 7z lists the extended attributes of a file as files "name:attribute".
    for path in list(reference):
        if ":com.apple." in path:
            reference.pop(path)
    differences = 0
    for path in sorted(set(reference) | set(ours)):
        a, b = reference.get(path), ours.get(path)
        if a == b:
            continue
        if a is not None and b is not None and a[:2] == b[:2]:
            kind = "mode"
        else:
            kind = "content"
        differences += 1
        if differences <= 30:
            print("%s: 7z %s, ours %s" % (path, a, b))
    print("%d entries (7z) %d (ours), %d links that 7z refuses, "
          "%d differences, %d read errors" %
          (len(reference), len(ours), len(skipped), differences, errors))
    shutil.rmtree(scratch, ignore_errors=True)
    sys.exit(1 if differences or errors else 0)


main()
