#!/usr/bin/env python3
# Compares the tarball of an SDK with the directory that it was made from: the
# tarball has the entries of the directory below <name>/, with the type, the
# permission bits, owner, time, content and link target of each, plus what
# --add copies in (a directory of the toolchain into the SDK, replacing files
# with the same path; --add-contents leaves out the directory itself, which is
# then made by the tool) and the directories above it that tar needs.
#
# With --reproducible the expectation is the reproducible form: owner 0:0, modes
# 0755 (directories, links and executables) and 0644, time 2000-01-01.
#
# Usage: compare-tree-tar.py <tarball> <name> <directory>
#            [--add|--add-contents <source directory>:<path in the SDK>]...
#            [--reproducible]

import gzip
import hashlib
import os
import stat
import sys
import tarfile

REPRODUCIBLE_TIME = 946684800


def open_tar(path):
    """The tar stream of a file; the .tar.gz files have a gzip member for each
    block, which Python's stream mode does not read."""
    if path.endswith(".gz"):
        return tarfile.open(fileobj=gzip.open(path, "rb"), mode="r|")
    return tarfile.open(path, "r|*")


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def walk(base, prefix, want, replace):
    """Adds the entries below 'base' as 'prefix/<path>'; with 'replace' they
    take the place of what is there."""
    for directory, names, files in os.walk(base):
        rel = os.path.relpath(directory, base)
        for name in sorted(names + files):
            path = os.path.join(directory, name)
            st = os.lstat(path)
            key = prefix + "/" + os.path.normpath(os.path.join(rel, name))
            if stat.S_ISDIR(st.st_mode):
                kind, extra = "dir", None
            elif stat.S_ISLNK(st.st_mode):
                kind, extra = "symlink", os.readlink(path)
            else:
                kind, extra = "file", digest(path)
            if key in want and not replace and kind == "dir":
                continue
            want[key] = (kind, extra, st)


def implied(prefix, dest, want):
    parts = dest.split("/")
    for i in range(1, len(parts) + 1):
        want.setdefault(prefix + "/" + "/".join(parts[:i]), None)


def main():
    args = sys.argv[1:]
    reproducible = "--reproducible" in args
    args = [a for a in args if a != "--reproducible"]
    tarball, name, source = args[:3]
    adds = []
    i = 3
    while i < len(args):
        assert args[i] in ("--add", "--add-contents")
        adds.append(args[i + 1].split(":", 1) + [args[i] == "--add"])
        i += 2
    want = {name: ("dir", None, os.lstat(source))}
    walk(source, name, want, False)
    for src, dest, itself in adds:
        implied(name, dest, want)
        walk(src, name + "/" + dest, want, True)

        if itself:
            want[name + "/" + dest] = ("dir", None, os.lstat(src))
    problems = []
    seen = []
    with open_tar(tarball) as tar:
        for member in tar:
            path = member.name.rstrip("/")
            seen.append(path)
            if path not in want:
                problems.append("unexpected: " + path)
                continue
            expected = want[path]
            if expected is None:
                continue  # a directory that tar needs
            kind, extra, st = expected
            if member.isdir():
                got = ("dir", None)
            elif member.issym():
                got = ("symlink", member.linkname)
            elif member.isreg():
                h = hashlib.sha256()
                f = tar.extractfile(member)
                for block in iter(lambda: f.read(1 << 20), b""):
                    h.update(block)
                got = ("file", h.hexdigest())
            else:
                got = ("other", None)
            if got != (kind, extra):
                problems.append("differs: %s: %s != %s" %
                                (path, got, (kind, extra)))
            mode = stat.S_IMODE(st.st_mode)
            if reproducible:
                uid, gid, mtime = 0, 0, REPRODUCIBLE_TIME
                mode = 0o755 if (kind != "file" or mode & 0o111) else 0o644
            else:
                uid, gid, mtime = st.st_uid, st.st_gid, int(st.st_mtime)
            if kind == "symlink" and not reproducible:
                mode = member.mode  # the mode of a link is not used
            if (member.mode, member.uid, member.gid, member.mtime) != \
                    (mode, uid, gid, mtime):
                problems.append("attributes of %s: %o %d:%d %d, expected "
                                "%o %d:%d %d" %
                                (path, member.mode, member.uid, member.gid,
                                 member.mtime, mode, uid, gid, mtime))
    for path in sorted(set(want) - set(seen)):
        problems.append("missing: " + path)
    if len(seen) != len(set(seen)):
        problems.append("a path is in the tarball more than once")
    for line in problems[:30]:
        print(line)
    print("%d entries, %d problems" % (len(seen), len(problems)))
    sys.exit(1 if problems else 0)


main()
