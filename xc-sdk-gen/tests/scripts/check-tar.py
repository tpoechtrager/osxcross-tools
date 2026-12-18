#!/usr/bin/env python3
# Checks a tarball of an SDK against an expectation: the paths, the type of
# each entry, the targets of symbolic links, the SHA-256 of files and the
# executable bit. The expectation is a text file with a line for each entry:
#
#   <path> TAB <dir|file|symlink> TAB <sha256 or -> TAB <target or -> TAB <0|1>
#
# With --attributes (a file of lines "key=value"), the owner, group, modes and
# times of all entries are checked as well: owner=<uid>:<gid>, no-names,
# modes=<dir/exec mode>,<other mode>, mtime=<max time> or mtime=<time> for
# all entries. Prints the differences, exits with 1 if there are any.
#
# Usage: check-tar.py <tarball> <expectation> [<attributes>]

import gzip
import hashlib
import sys
import tarfile


def open_tar(path):
    """The tar stream of a file. Python's stream mode reads only the first
    member of a gzip file, and the tarballs of --format gz have one member
    for each block of the data."""
    if path.endswith(".gz"):
        return tarfile.open(fileobj=gzip.open(path, "rb"), mode="r|")
    return tarfile.open(path, "r|*")


def main():
    want = {}
    for line in open(sys.argv[2], encoding="utf-8").read().split("\n"):
        if not line:
            continue
        path, kind, digest, link, exe = line.split("\t")
        want[path] = (kind, digest, link, exe == "1")
    attributes = {}
    if len(sys.argv) > 3:
        for line in open(sys.argv[3]).read().split("\n"):
            if "=" in line:
                key, value = line.split("=", 1)
                attributes[key] = value
    problems = []
    seen = []
    with open_tar(sys.argv[1]) as tar:
        for member in tar:
            path = member.name.rstrip("/")
            seen.append(path)
            if path not in want:
                problems.append("unexpected: " + path)
                continue
            kind, digest, link, exe = want[path]
            if member.isdir():
                got = ("dir", "-", "-", False)
            elif member.issym():
                got = ("symlink", "-", member.linkname, False)
            elif member.isreg():
                h = hashlib.sha256()
                f = tar.extractfile(member)
                while True:
                    block = f.read(1 << 20)
                    if not block:
                        break
                    h.update(block)
                got = ("file", h.hexdigest(), "-", bool(member.mode & 0o111))
            else:
                got = ("other", "-", "-", False)
            if got != (kind, digest, link, exe if kind == "file" else False):
                problems.append("differs: %s: %s != %s" %
                                (path, got, (kind, digest, link, exe)))
            if "owner" in attributes:
                if "%d:%d" % (member.uid, member.gid) != attributes["owner"]:
                    problems.append("owner of %s: %d:%d" %
                                    (path, member.uid, member.gid))
            if "no-names" in attributes and (member.uname or member.gname):
                problems.append("names of %s: %s %s" %
                                (path, member.uname, member.gname))
            if "modes" in attributes:
                exe_mode, other = [int(x, 8) for x in
                                   attributes["modes"].split(",")]
                expected = exe_mode if (member.isdir() or member.issym() or
                                        member.mode & 0o111) else other
                if member.mode != expected:
                    problems.append("mode of %s: %o, expected %o" %
                                    (path, member.mode, expected))
            if "mtime" in attributes:
                limit = int(attributes["mtime"])
                if "mtime-all" in attributes:
                    if member.mtime != limit:
                        problems.append("time of %s: %d" % (path, member.mtime))
                elif member.mtime > limit:
                    problems.append("time of %s: %d" % (path, member.mtime))
    for path in sorted(set(want) - set(seen)):
        problems.append("missing: " + path)
    if len(seen) != len(set(seen)):
        problems.append("a path is in the tarball more than once")
    for line in problems[:30]:
        print(line)
    print("%d entries, %d problems" % (len(seen), len(problems)))
    sys.exit(1 if problems else 0)


main()
