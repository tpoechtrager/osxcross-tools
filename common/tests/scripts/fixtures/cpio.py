# Test data for archive/cpio: archives that GNU cpio and bsdtar write (odc,
# newc and crc), archives that a small writer here makes in the shape of the
# Xcode .xip files (odc, hard links with the data in every link, the
# trailer and zero padding to 512 bytes), and damaged ones.
#
# The expected result is a listing from a reader written here in Python,
# which is checked against 'cpio -it' while the data is made:
#
#   <header offset> TAB <data offset> TAB <size> TAB <mode in octal> TAB
#   <uid> TAB <gid> TAB <nlink> TAB <mtime> TAB <dev> TAB <ino> TAB <rdev>
#   TAB <name>
#
# and ends with the line "end <offset after the trailer>". The test compares
# the data with the bytes of the archive at <data offset>, so that the
# offsets must be right; they are checked against the files of the tree.

import os
import shutil
import stat
import subprocess
import tempfile

from . import common


def parse(data):
    """Reads odc, newc and crc archives. Returns the list of entries (dicts)
    and the offset after the trailer."""
    entries = []
    pos = 0
    while True:
        magic = data[pos:pos + 6]
        entry = {"header": pos}
        if magic == b"070707":
            widths = [("dev", 6), ("ino", 6), ("mode", 6), ("uid", 6),
                      ("gid", 6), ("nlink", 6), ("rdev", 6), ("mtime", 11),
                      ("namesize", 6), ("size", 11)]
            at = pos + 6
            for key, width in widths:
                entry[key] = int(data[at:at + width], 8)
                at += width
            name_at = at
            entry["name"] = data[name_at:name_at + entry["namesize"] - 1]
            at = name_at + entry["namesize"]
            entry["data"] = at
            nxt = at + entry["size"]
        elif magic in (b"070701", b"070702"):
            keys = ["ino", "mode", "uid", "gid", "nlink", "mtime", "size",
                    "devmajor", "devminor", "rdevmajor", "rdevminor",
                    "namesize", "check"]
            at = pos + 6
            for key in keys:
                entry[key] = int(data[at:at + 8], 16)
                at += 8
            entry["dev"] = entry["devmajor"] << 32 | entry["devminor"]
            entry["rdev"] = entry["rdevmajor"] << 32 | entry["rdevminor"]
            name_at = at
            entry["name"] = data[name_at:name_at + entry["namesize"] - 1]
            at = name_at + entry["namesize"]
            at = (at + 3) & ~3
            entry["data"] = at
            nxt = (at + entry["size"] + 3) & ~3
        else:
            raise ValueError("bad magic at %d" % pos)
        if entry["name"] == b"TRAILER!!!":
            return entries, name_at + entry["namesize"]
        entries.append(entry)
        pos = nxt


def listing(data):
    entries, end = parse(data)
    lines = []
    for e in entries:
        lines.append("\t".join(str(x) for x in (
            e["header"], e["data"], e["size"], "%o" % e["mode"], e["uid"],
            e["gid"], e["nlink"], e["mtime"], e["dev"], e["ino"], e["rdev"],
            e["name"].decode("utf-8"))))
    lines.append("end %d" % end)
    return ("\n".join(lines) + "\n").encode("utf-8"), entries


def find_cpio():
    """GNU's or libarchive's cpio. That of OpenBSD has neither --quiet nor
    long names."""
    tool = shutil.which("cpio")
    if tool and subprocess.run([tool, "--version"], stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL).returncode == 0:
        return tool
    return None


def check_with_cpio(data, entries):
    tool = find_cpio()
    if not tool:
        return
    p = subprocess.run([tool, "-it", "--quiet"], input=data,
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    names = p.stdout.decode("utf-8").splitlines()
    assert names == [e["name"].decode("utf-8") for e in entries], names


def make_tree(root):
    os.makedirs(os.path.join(root, "dir", "sub"))
    os.makedirs(os.path.join(root, "empty-dir"))
    long_dir = os.path.join(root, "d" * 100, "e" * 100, "f" * 50)
    os.makedirs(long_dir)
    sizes = [0, 1, 2, 3, 4, 5, 75, 76, 77, 109, 110, 111, 4095, 4096, 300000]
    for size in sizes:
        with open(os.path.join(root, "dir", "file-%d" % size), "wb") as f:
            f.write(common.random_bytes("f%d" % size, size))
    with open(os.path.join(root, "dir", "sub", "with space"), "wb") as f:
        f.write(b"x" * 33)
    with open(os.path.join(root, "café €"), "wb") as f:
        f.write(b"utf-8 name\n")
    with open(os.path.join(long_dir, "g" * 100 + ".txt"), "wb") as f:
        f.write(b"a path of more than 300 bytes\n")
    os.symlink("file-5", os.path.join(root, "dir", "link"))
    os.symlink("x" * 300, os.path.join(root, "dir", "long-link"))
    os.link(os.path.join(root, "dir", "file-4096"),
            os.path.join(root, "dir", "hardlink-a"))
    os.link(os.path.join(root, "dir", "file-4096"),
            os.path.join(root, "dir", "hardlink-b"))
    os.mkfifo(os.path.join(root, "dir", "fifo"))
    path = os.path.join(root, "dir", "setuid")
    with open(path, "wb") as f:
        f.write(b"#!/bin/sh\n")
    os.chmod(path, 0o4755)
    path = os.path.join(root, "dir", "read-only")
    with open(path, "wb") as f:
        f.write(b"x")
    os.chmod(path, 0o444)
    os.chmod(os.path.join(root, "empty-dir"), 0o1777)
    os.chmod(os.path.join(root, "dir", "sub"), 0o2755)


def tool_cases(m):
    work = tempfile.mkdtemp()
    try:
        tree = os.path.join(work, "tree")
        os.mkdir(tree)
        make_tree(tree)
        names = subprocess.run(["find", ".", "-mindepth", "1"], cwd=tree,
                               stdout=subprocess.PIPE, check=True
                               ).stdout.decode("utf-8")
        names = "\n".join(sorted(names.splitlines())) + "\n"
        cpio = find_cpio()
        tar = shutil.which("bsdtar")
        for fmt in ("odc", "newc", "crc"):
            if cpio:
                p = subprocess.run([cpio, "-o", "--quiet", "-H", fmt],
                                   input=names.encode("utf-8"), cwd=tree,
                                   stdout=subprocess.PIPE)
                if p.returncode == 0:
                    add(m, "gnu-cpio-" + fmt, p.stdout)
            if tar and fmt != "crc":
                p = subprocess.run([tar, "--format", fmt, "-cf", "-", "."],
                                   cwd=tree, stdout=subprocess.PIPE)
                if p.returncode == 0:
                    add(m, "bsdtar-" + fmt, p.stdout)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def add(m, case, data):
    text, entries = listing(data)
    check_with_cpio(data, entries)
    m.add(case, "cpio", data, text)


def odc(entries, trailer=True, pad=0):
    """An odc archive like the one in an .xip: entries are dicts with name,
    mode, data and optional uid, gid, nlink, mtime, ino, dev."""
    out = bytearray()
    for e in entries + ([{"name": "TRAILER!!!", "mode": 0, "data": b"",
                          "nlink": 1}] if trailer else []):
        name = e["name"].encode("utf-8") + b"\0"
        out += b"070707"
        for value, width in ((e.get("dev", 0), 6), (e.get("ino", 0), 6),
                             (e["mode"], 6), (e.get("uid", 0), 6),
                             (e.get("gid", 0), 6), (e.get("nlink", 1), 6),
                             (e.get("rdev", 0), 6), (e.get("mtime", 0), 11),
                             (len(name), 6), (len(e["data"]), 11)):
            out += ("%0*o" % (width, value)).encode("ascii")
        out += name + e["data"]
    out += bytes(pad)
    return bytes(out)


def synthetic_cases(m):
    d, f, l = 0o040755, 0o100644, 0o120777
    base = [
        {"name": ".", "mode": d, "data": b"", "nlink": 3, "gid": 80},
        {"name": "./Xcode.app", "mode": d, "data": b"", "nlink": 2,
         "ino": 1},
        {"name": "./Xcode.app/a", "mode": f, "data": b"hello", "ino": 2,
         "mtime": 1520558464, "dev": 1},
        {"name": "./Xcode.app/b", "mode": f, "data": b"hello", "ino": 2,
         "nlink": 2, "dev": 1},
        {"name": "./Xcode.app/link", "mode": l, "data": b"a", "ino": 3},
        {"name": "./Xcode.app/empty", "mode": f, "data": b"", "ino": 4,
         "mtime": 0o77777777777},
        {"name": "./Xcode.app/big-ids", "mode": f, "data": b"1",
         "uid": 0o777777, "gid": 0o777777, "ino": 0o777777, "dev": 0o777777,
         "rdev": 0o777777, "nlink": 0o777777},
    ]
    add(m, "synthetic-xip", odc(base, pad=300))
    add(m, "synthetic-only-trailer", odc([]))
    add(m, "synthetic-no-padding", odc(base))
    add(m, "synthetic-padding-512", odc(base, pad=512 - len(odc(base)) % 512))
    # No trailer: valid so far, but the end is not reached.
    data = odc(base, trailer=False)
    m.add("synthetic-no-trailer", "cpio", data, (
        "\n".join("\t".join(str(x) for x in (
            e["header"], e["data"], e["size"], "%o" % e["mode"], e["uid"],
            e["gid"], e["nlink"], e["mtime"], e["dev"], e["ino"], e["rdev"],
            e["name"].decode())) for e in parse(data + odc([]))[0]) +
        "\nend none\n").encode())
    names = [{"name": "n" * k, "mode": f, "data": b"x" * (k % 7)}
             for k in (1, 2, 5, 31, 255, 1000, 4095)]
    add(m, "synthetic-names", odc(names))

    good = odc(base, pad=0)
    bad = {
        "empty": b"",
        "bad-magic": b"070706" + good[6:],
        "magic-only": b"070707",
        "digit-letter": good[:6 + 6 + 6] + b"7a7755" + good[6 + 6 + 6 + 6:],
        "digit-space": good[:6 + 2] + b" 0000" + good[6 + 7:],
        "digit-eight": good[:6 + 6 + 6] + b"000089" + good[6 + 6 + 6 + 6:],
        "name-size-zero": good[:6 + 6 * 7 + 11] + b"000000" + good[
            6 + 6 * 7 + 11 + 6:],
        "name-size-huge": good[:6 + 6 * 7 + 11] + b"010001" + good[
            6 + 6 * 7 + 11 + 6:],
        "name-without-nul": good[:77] + b"X" + good[78:],
        "name-with-nul-inside": odc([{"name": "ab", "mode": f,
                                      "data": b""}]).replace(b"ab\0",
                                                              b"a\0\0"),
        "truncated-header": good[:40],
        "truncated-name": good[:77],
        "garbage-after-entry": good[:80] + b"\xff" * 100,
    }
    for name, data in bad.items():
        # A cut stream is not an error until the end is wanted; only what the
        # reader must refuse goes in here.
        if name.startswith("truncated") or name in ("empty", "magic-only"):
            continue
        m.add("invalid-" + name, "cpio", data, None)


def write(directory):
    m = common.Manifest(directory)
    tool_cases(m)
    synthetic_cases(m)
    m.close()
