#!/usr/bin/env python3
# Compares two tarballs of the same SDK by what matters for OSXCross: the
# paths, the type of each entry, the targets of symbolic links, the SHA-256
# of the content of files and the executable bit. Times, owners, modes other
# than the executable bit and whether a file is a hard link or a copy do not
# matter. Prints the differences and exits with 1 if there are any.
#
# Usage: compare-tars.py [--squeeze-slashes] <a.tar.xz> <b.tar.xz>
#
# --squeeze-slashes: a repeated '/' in the target of a symbolic link counts as
# one (7z writes the links of a disk image that way; the volume has the
# repeated one).

import gzip
import hashlib
import sys
import tarfile


SQUEEZE = False


def open_tar(path):
    """The tar stream of a file. Python's stream mode reads only the first
    member of a gzip file, and the tarballs of --format gz have one member
    for each block of the data."""
    if path.endswith(".gz"):
        return tarfile.open(fileobj=gzip.open(path, "rb"), mode="r|")
    return tarfile.open(path, "r|*")


def scan(path):
    entries = {}
    names = []
    with open_tar(path) as tar:
        for member in tar:
            name = member.name.rstrip("/")
            names.append(name)
            if member.isdir():
                entries[name] = ("dir",)
            elif member.issym():
                target = member.linkname
                while SQUEEZE and "//" in target:
                    target = target.replace("//", "/")
                entries[name] = ("symlink", target)
            elif member.isreg() or member.islnk():
                digest = "(hard link to %s)" % member.linkname
                if member.isreg():
                    h = hashlib.sha256()
                    f = tar.extractfile(member)
                    while True:
                        block = f.read(1 << 20)
                        if not block:
                            break
                        h.update(block)
                    digest = h.hexdigest()
                entries[name] = ("file", digest, bool(member.mode & 0o111))
            else:
                entries[name] = ("other", member.type)
    return entries, names


def main():
    global SQUEEZE
    args = sys.argv[1:]
    if args and args[0] == "--squeeze-slashes":
        SQUEEZE = True
        args = args[1:]
    sys.argv = [sys.argv[0]] + args
    a, names_a = scan(sys.argv[1])
    b, names_b = scan(sys.argv[2])
    problems = []
    if len(names_a) != len(set(names_a)):
        problems.append("%s has paths more than once" % sys.argv[1])
    if len(names_b) != len(set(names_b)):
        problems.append("%s has paths more than once" % sys.argv[2])
    for name in sorted(set(a) - set(b)):
        problems.append("only in %s: %s" % (sys.argv[1], name))
    for name in sorted(set(b) - set(a)):
        problems.append("only in %s: %s" % (sys.argv[2], name))
    for name in sorted(set(a) & set(b)):
        if a[name] != b[name]:
            problems.append("differs: %s: %s != %s" % (name, a[name], b[name]))
    for line in problems[:50]:
        print(line)
    if len(problems) > 50:
        print("... and %d more" % (len(problems) - 50))
    print("%d entries, %d differences" % (len(set(a) | set(b)), len(problems)))
    sys.exit(1 if problems else 0)


main()
