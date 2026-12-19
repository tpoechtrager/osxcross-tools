# Test data for archive/cpio-links: archives with hard links that GNU cpio and
# bsdtar write in the odc, newc and crc formats (the odc archives have the
# data with every link, the newc and crc archives with the last link only,
# bsdtar's with whichever it chooses), and a small writer here for the
# conventions that no tool writes (the data with the first or a middle link).
#
# The expectation is what an extraction with the tools makes, so it does not
# depend on this code: the files below the top directory, one line each:
#
#   <path> TAB <size> TAB <sha256 of the content>
#
# The hard links come out as files with the content of their file.

import hashlib
import os
import shutil
import subprocess
import tempfile

from . import common, cpio


def make_tree(root):
    for d in ("dirA", "dirB/sub", "dirC"):
        os.makedirs(os.path.join(root, d))
    big = common.random_bytes("links-big", 3000)
    with open(os.path.join(root, "dirA", "f1"), "wb") as f:
        f.write(big)
    os.link(os.path.join(root, "dirA", "f1"),
            os.path.join(root, "dirB", "sub", "f1-link"))
    os.link(os.path.join(root, "dirA", "f1"),
            os.path.join(root, "dirA", "f1-third"))
    # Empty files that are links of each other.
    with open(os.path.join(root, "dirA", "e1"), "wb"):
        pass
    os.link(os.path.join(root, "dirA", "e1"),
            os.path.join(root, "dirB", "e1-link"))
    # A pair across directories, and a file that is not linked.
    with open(os.path.join(root, "dirC", "pair-x"), "wb") as f:
        f.write(common.random_bytes("links-pair", 70000))
    os.link(os.path.join(root, "dirC", "pair-x"),
            os.path.join(root, "dirB", "pair-y"))
    with open(os.path.join(root, "dirC", "solo"), "wb") as f:
        f.write(b"not linked")


def expectation(root):
    lines = []
    for base, dirs, files in os.walk(root):
        dirs.sort()
        for name in sorted(files):
            path = os.path.join(base, name)
            data = open(path, "rb").read()
            lines.append("%s\t%d\t%s" % (os.path.relpath(path, root),
                                         len(data),
                                         hashlib.sha256(data).hexdigest()))
    return ("\n".join(sorted(lines)) + "\n").encode("utf-8")


def tool_cases(m):
    cpio_tool = shutil.which("cpio")
    tar = shutil.which("bsdtar")
    work = tempfile.mkdtemp()
    try:
        tree = os.path.join(work, "tree")
        os.mkdir(tree)
        make_tree(tree)
        expected = expectation(tree)
        names = subprocess.run(["find", ".", "-mindepth", "1"], cwd=tree,
                               stdout=subprocess.PIPE, check=True
                               ).stdout.decode("utf-8")
        names = "\n".join(sorted(names.splitlines())) + "\n"
        for fmt in ("odc", "newc", "crc"):
            if cpio_tool:
                p = subprocess.run([cpio_tool, "-o", "--quiet", "-H", fmt],
                                   input=names.encode("utf-8"), cwd=tree,
                                   stdout=subprocess.PIPE)
                if p.returncode == 0:
                    check(p.stdout, expected, work, extract_cpio=cpio_tool)
                    m.add("gnu-cpio-" + fmt, "cpio", p.stdout, expected)
            if tar and fmt != "crc":
                p = subprocess.run([tar, "--format", fmt, "-cf", "-", "."],
                                   cwd=tree, stdout=subprocess.PIPE)
                if p.returncode == 0:
                    check(p.stdout, expected, work, extract_tar=tar)
                    m.add("bsdtar-" + fmt, "cpio", p.stdout, expected)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def check(data, expected, work, extract_cpio=None, extract_tar=None):
    """The reference tool extracts the archive to what is expected."""
    out = os.path.join(work, "extract")
    shutil.rmtree(out, ignore_errors=True)
    os.mkdir(out)
    if extract_cpio:
        subprocess.run([extract_cpio, "-id", "--quiet"], input=data, cwd=out,
                       check=True)
    else:
        subprocess.run([extract_tar, "-xf", "-"], input=data, cwd=out,
                       check=True)
    assert expectation(out) == expected


def synthetic_cases(m):
    """Archives in the conventions of writers that no tool here has: odc with
    the data with the first link, with a middle link, and links with sizes
    that disagree."""
    f = 0o100644
    d = 0o040755
    data = common.random_bytes("synthetic-links", 1234)

    def entry(name, content, ino, nlink=2):
        return {"name": name, "mode": f, "data": content, "ino": ino,
                "nlink": nlink, "dev": 7}

    def archive(entries):
        base = [{"name": "dirA", "mode": d, "data": b"", "nlink": 2},
                {"name": "dirB", "mode": d, "data": b"", "nlink": 2}]
        return cpio.odc(base + entries)

    def expect(files):
        return ("\n".join("%s\t%d\t%s" % (p, len(c),
                                          hashlib.sha256(c).hexdigest())
                          for p, c in sorted(files.items())) +
                "\n").encode("utf-8")

    # The data with the first link.
    m.add("odc-first", "cpio", archive([
        entry("dirA/x", data, 5, 3), entry("dirB/y", b"", 5, 3),
        entry("dirB/z", b"", 5, 3)]),
        expect({"dirA/x": data, "dirB/y": data, "dirB/z": data}))
    # The data with the link in the middle.
    m.add("odc-middle", "cpio", archive([
        entry("dirA/x", b"", 5, 3), entry("dirB/y", data, 5, 3),
        entry("dirB/z", b"", 5, 3)]),
        expect({"dirA/x": data, "dirB/y": data, "dirB/z": data}))
    # No link has data: empty files.
    m.add("odc-empty", "cpio", archive([
        entry("dirA/x", b"", 5), entry("dirB/y", b"", 5)]),
        expect({"dirA/x": b"", "dirB/y": b""}))
    # The data in every link, as the old pax archives have it.
    m.add("odc-every", "cpio", archive([
        entry("dirA/x", data, 5), entry("dirB/y", data, 5)]),
        expect({"dirA/x": data, "dirB/y": data}))
    # Two links with data and one without: it is not known which data the
    # third one should get (the reader of the tests expects an error).
    m.add("odc-ambiguous", "cpio", archive([
        entry("dirA/x", data, 5, 3), entry("dirB/y", data, 5, 3),
        entry("dirB/z", b"", 5, 3)]), None)
    # A partner that is not in the archive: a file with nlink 2 and its data.
    m.add("odc-partner-missing", "cpio", archive([
        entry("dirA/x", data, 5)]), expect({"dirA/x": data}))


def write(directory):
    m = common.Manifest(directory)
    tool_cases(m)
    synthetic_cases(m)
    m.close()
