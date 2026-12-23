#!/usr/bin/env python3
# Compares what "xc-unpack x" wrote with what an independent reader wrote.
#
#   compare-extract.py manifest <dir> -o <file>
#       One line of JSON for each entry below <dir>: path, type, mode, mtime,
#       size, SHA-256 and link target. Runs with the python3 of macOS.
#
#   compare-extract.py compare <reference> <ours> [--allow <name>]...
#       Lists the differences of two manifests. Each exception is off unless
#       asked for and is counted:
#         special-bits       setuid, setgid and sticky, which "x" does not set
#         macho-signature    Mach-O files that differ only in the signature
#         empty-dirs-ref     directories without files that only the
#                            reference has
#         empty-dirs-ours    the same, that only ours has
#         mtime              every mtime, for a reference whose archive has
#                            none
#         xattr-files        extended attributes that the reference (7z) wrote
#                            as files "<name>:<attribute>"
#         hfs-private        the directories of an HFS+ volume that hold the
#                            data of hard links, which macOS does not list
#
#   compare-extract.py check <archive> --tool <xc-unpack> --work <dir>
#                      [--reference <file>] [--allow <name>]...
#       Extracts the archive, writes its manifest to <dir>/full.manifest,
#       compares it with the reference and then extracts five selections,
#       each of which must equal the same part of the complete tree. The
#       trees are deleted as they are compared; <dir> must not exist.
#
# Owners, extended attributes and resource forks are not recorded. Hard links
# are compared as the files they are. The mtime and mode of the top directory
# are not compared, nor the modes of symbolic links.

import argparse
import hashlib
import json
import os
import shutil
import stat
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ALLOW = ("special-bits", "macho-signature", "empty-dirs-ref",
         "empty-dirs-ours", "mtime", "hfs-private",
         "xattr-files")
# The second name is how 7z writes the one that starts with NUL characters.
HFS_PRIVATE = (".HFS+ Private Directory Data\r", "[HFS+ Private Data]")


def macho_slice(data):
    """The SHA-256 of a thin Mach-O file without its code signature, or None
    if it is not one."""
    magics = {b"\xce\xfa\xed\xfe": ("<", False), b"\xcf\xfa\xed\xfe":
              ("<", True), b"\xfe\xed\xfa\xce": (">", False),
              b"\xfe\xed\xfa\xcf": (">", True)}
    if data[:4] not in magics:
        return None
    order, wide = magics[data[:4]]
    head = 32 if wide else 28
    if len(data) < head:
        return None
    ncmds = struct.unpack_from(order + "I", data, 16)[0]
    out = bytearray(data)
    at = head
    end = len(data)
    for _ in range(ncmds):
        if at + 8 > len(data):
            return None
        cmd, size = struct.unpack_from(order + "II", data, at)
        if size < 8 or at + size > len(data):
            return None
        if cmd == 0x1d:  # LC_CODE_SIGNATURE
            end = struct.unpack_from(order + "I", data, at + 8)[0]
            out[at + 12:at + 16] = bytes(4)
        elif cmd in (0x1, 0x19) and data[at + 8:at + 18] == b"__LINKEDIT":
            if cmd == 0x19:
                out[at + 32:at + 40] = bytes(8)
                out[at + 48:at + 56] = bytes(8)
            else:
                out[at + 28:at + 32] = bytes(4)
                out[at + 36:at + 40] = bytes(4)
        at += size
    return hashlib.sha256(bytes(out[:end])).hexdigest()


def unsigned_hash(data):
    if data[:4] not in (b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf"):
        return macho_slice(data)
    wide = data[3:4] == b"\xbf"
    if len(data) < 8:
        return None
    count = struct.unpack_from(">I", data, 4)[0]
    if count == 0 or count > 30:  # a Java class file has its version here
        return None
    parts = []
    for i in range(count):
        entry = 8 + i * (32 if wide else 20)
        if entry + 20 > len(data):
            return None
        cpu, sub = struct.unpack_from(">II", data, entry)
        offset, size = struct.unpack_from(">QQ" if wide else ">II", data,
                                          entry + 8)
        part = macho_slice(data[offset:offset + size])
        if part is None:
            return None
        parts.append("%d:%d:%s" % (cpu, sub, part))
    return hashlib.sha256(" ".join(parts).encode()).hexdigest()


def file_hashes(full):
    digest = hashlib.sha256()
    with open(full, "rb") as f:
        head = f.read(4)
        macho = head in (b"\xce\xfa\xed\xfe", b"\xcf\xfa\xed\xfe",
                         b"\xfe\xed\xfa\xce", b"\xfe\xed\xfa\xcf",
                         b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf")
        f.seek(0)
        if macho:
            data = f.read()
            digest.update(data)
            return digest.hexdigest(), unsigned_hash(data)
        while True:
            block = f.read(1 << 20)
            if not block:
                break
            digest.update(block)
    return digest.hexdigest(), None


def walk(root):
    entries = []
    pending = [""]
    while pending:
        parent = pending.pop()
        for name in os.listdir(os.path.join(root, parent)):
            path = parent + "/" + name if parent else name
            full = os.path.join(root, path)
            info = os.lstat(full)
            entry = {"path": path, "mode": stat.S_IMODE(info.st_mode),
                     "mtime": info.st_mtime_ns // 1000000000}
            if stat.S_ISDIR(info.st_mode):
                entry["type"] = "dir"
                pending.append(path)
            elif stat.S_ISLNK(info.st_mode):
                entry["type"] = "symlink"
                entry["link"] = os.readlink(full)
            elif stat.S_ISREG(info.st_mode):
                entry["type"] = "file"
                entry["size"] = info.st_size
            else:
                entry["type"] = "other"
            entries.append(entry)
    return entries


def make_manifest(root, out, jobs):
    entries = walk(root)

    def fill(entry):
        if entry["type"] != "file":
            return
        entry["sha256"], unsigned = file_hashes(os.path.join(root,
                                                             entry["path"]))
        if unsigned:
            entry["unsigned"] = unsigned

    with ThreadPoolExecutor(jobs) as pool:
        list(pool.map(fill, entries))
    entries.sort(key=lambda e: e["path"])
    with open(out, "w") as f:
        for entry in entries:
            f.write(json.dumps(entry, sort_keys=True) + "\n")
    return entries


def load(path):
    result = {}
    with open(path) as f:
        for line in f:
            entry = json.loads(line)
            result[entry["path"]] = entry
    return result


def counts(manifest):
    total = {"file": 0, "dir": 0, "symlink": 0, "other": 0}
    for entry in manifest.values():
        total[entry["type"]] += 1
    return "%d files, %d directories, %d symbolic links, %d others" % (
        total["file"], total["dir"], total["symlink"], total["other"])


def holds_only_directories(manifest):
    """The paths of the directories that have no file or link below."""
    used = set()
    for path, entry in manifest.items():
        if entry["type"] != "dir":
            parts = path.split("/")
            for i in range(1, len(parts)):
                used.add("/".join(parts[:i]))
    return set(p for p, e in manifest.items()
               if e["type"] == "dir" and p not in used)


def differences(reference, ours, allow, limit=50):
    """(number of differences, lines of the first ones, exception counts)."""
    found = []
    applied = dict((name, 0) for name in allow)
    empty_ref = holds_only_directories(reference)
    empty_ours = holds_only_directories(ours)
    for path in sorted(set(reference) | set(ours)):
        if "hfs-private" in allow and path.split("/")[0] in HFS_PRIVATE:
            applied["hfs-private"] += 1
            continue
        a, b = reference.get(path), ours.get(path)
        if ("xattr-files" in allow and b is None and ":com.apple." in path and
                path.split(":com.apple.")[0] in reference):
            applied["xattr-files"] += 1
            continue
        if a is None or b is None:
            name = "empty-dirs-ref" if b is None else "empty-dirs-ours"
            empty = empty_ref if b is None else empty_ours
            if name in allow and path in empty:
                applied[name] += 1
            elif b is None:
                found.append((path, "only in the reference (%s)" % a["type"]))
            else:
                found.append((path, "only in ours (%s)" % b["type"]))
            continue
        if a["type"] != b["type"]:
            found.append((path, "type %s, expected %s" % (b["type"],
                                                          a["type"])))
            continue
        signature = False
        if a["type"] == "file" and a["sha256"] != b["sha256"]:
            if ("macho-signature" in allow and a.get("unsigned") and
                    a.get("unsigned") == b.get("unsigned")):
                applied["macho-signature"] += 1
                signature = True
            else:
                found.append((path, "content: size %d sha256 %s, expected "
                              "size %d sha256 %s" %
                              (b["size"], b["sha256"][:16], a["size"],
                               a["sha256"][:16])))
        if a["type"] == "file" and a["size"] != b["size"] and not signature \
                and a["sha256"] == b["sha256"]:
            found.append((path, "size %d, expected %d" % (b["size"],
                                                          a["size"])))
        if a["type"] == "symlink" and a["link"] != b["link"]:
            found.append((path, "link %r, expected %r" % (b["link"],
                                                          a["link"])))
        if a["type"] != "symlink" and a["mode"] != b["mode"]:
            if ("special-bits" in allow and a["mode"] & 0o777 == b["mode"] and
                    a["mode"] & 0o7000):
                applied["special-bits"] += 1
            else:
                found.append((path, "mode %o, expected %o (%s)" %
                              (b["mode"], a["mode"], a["type"])))
        if a["mtime"] != b["mtime"]:
            if "mtime" in allow:
                applied["mtime"] += 1
                continue
            found.append((path, "mtime %d, expected %d (%s)" %
                          (b["mtime"], a["mtime"], a["type"])))
    lines = ["  %s: %s" % (json.dumps(p), t) for p, t in found[:limit]]
    if len(found) > limit:
        lines.append("  ... and %d more" % (len(found) - limit))
    return len(found), lines, applied


def report(title, reference, ours, allow):
    number, lines, applied = differences(reference, ours, allow)
    print("%s\n reference: %s\n ours:      %s" % (title, counts(reference),
                                                  counts(ours)))
    for name in sorted(applied):
        print(" exception %s: %d" % (name, applied[name]))
    print(" differences: %d" % number)
    for line in lines:
        print(line)
    sys.stdout.flush()
    return number


def below(path, selection):
    return any(path == s or path.startswith(s + "/") for s in selection)


def listing(tool, archive):
    """(path, type, link, mtime) of "xc-unpack ls", paths without "./"."""
    out = subprocess.run([tool, "ls", "--raw", archive], check=True,
                         stdout=subprocess.PIPE).stdout
    result = []
    for line in out.decode("utf-8", "surrogateescape").split("\n"):
        fields = line.split("\t")
        if len(fields) >= 8:
            strip = lambda p: p[2:] if p.startswith("./") else p  # noqa
            result.append((strip(fields[0]), fields[1], strip(fields[7]),
                           fields[5]))
    return result


def selections(manifest, rows):
    """Five selections: (name, paths)."""
    files = sorted(p for p, e in manifest.items() if e["type"] == "file")
    dirs = sorted(p for p, e in manifest.items() if e["type"] == "dir")
    links = sorted(p for p, e in manifest.items() if e["type"] == "symlink")
    size = {}
    for path in manifest:
        parts = path.split("/")
        for i in range(1, len(parts)):
            parent = "/".join(parts[:i])
            size[parent] = size.get(parent, 0) + 1
    result = []
    hard = [(p, link) for p, kind, link, _ in rows
            if kind == "hardlink" and p in manifest]
    if hard:
        # Later links, without their first ones.
        chosen = [p for p, link in hard[::max(1, len(hard) // 50)]]
        chosen = [p for p in chosen
                  if not any(below(first, chosen) for q, first in hard
                             if q == p)]
        result.append(("hard links without their first link", chosen))
    else:
        result.append(("every tenth file", files[::max(1, len(files) // 50)]))
    if files:
        deepest = max(files, key=lambda p: (p.count("/"), p))
        result.append(("a single file", [deepest]))
    if dirs:
        fitting = [d for d in dirs if 5 <= size.get(d, 0) <= 2000]
        chosen = fitting[len(fitting) // 2] if fitting else dirs[0]
        result.append(("a directory", [chosen]))
    if links:
        result.append(("symbolic links", links[::max(1, len(links) // 20)]))
    else:
        result.append(("the last file", files[-1:]))
    if dirs and files:
        result.append(("a directory and files",
                       [dirs[len(dirs) // 3], files[0], files[-1]]))
    return result


def extract(tool, archive, target, paths):
    command = [tool, "x", archive, "-C", target]
    if paths:
        command += ["--"] + paths
    old = os.umask(0)
    try:
        subprocess.run(command, check=True)
    finally:
        os.umask(old)


def remove(tree):
    # Directories of the archive can be read-only.
    for path, dirs, _ in os.walk(tree):
        for name in dirs:
            full = os.path.join(path, name)
            if not os.path.islink(full):
                os.chmod(full, os.lstat(full).st_mode | 0o700)
    shutil.rmtree(tree)


def check(args):
    os.mkdir(args.work)
    tree = os.path.join(args.work, "tree")
    full = os.path.join(args.work, "full.manifest")
    extract(args.tool, args.archive, tree, [])
    make_manifest(tree, full, args.jobs)
    remove(tree)
    ours = load(full)
    print("complete tree: %s" % counts(ours))
    failed = 0
    if args.reference:
        failed += report("complete tree against the reference",
                         load(args.reference), ours, args.allow)
    rows = listing(args.tool, args.archive)
    # An archive without times: they are those of the extraction.
    timeless = ["mtime"] if rows and all(r[3] == "-" for r in rows) else []
    for number, (name, paths) in enumerate(selections(ours, rows)):
        part = os.path.join(args.work, "part%d" % number)
        extract(args.tool, args.archive, part, paths)
        got = make_manifest(part, part + ".manifest", args.jobs)
        remove(part)
        expected = dict((p, e) for p, e in ours.items() if below(p, paths))
        inside, above = {}, []
        for entry in got:
            if below(entry["path"], paths):
                inside[entry["path"]] = entry
            else:
                above.append(entry)
        bad = [e["path"] for e in above
               if e["type"] != "dir" or e["mode"] != 0o700 or
               not any(s.startswith(e["path"] + "/") for s in paths)]
        failed += report("selection: %s (%d paths)" % (name, len(paths)),
                         expected, inside, timeless)
        if bad:
            print(" entries outside of the selection: %s" % bad[:10])
            failed += len(bad)
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command")
    p = sub.add_parser("manifest")
    p.add_argument("dir")
    p.add_argument("-o", "--out", required=True)
    p.add_argument("-j", "--jobs", type=int, default=8)
    p = sub.add_parser("compare")
    p.add_argument("reference")
    p.add_argument("ours")
    p.add_argument("--allow", action="append", default=[], choices=ALLOW)
    p = sub.add_parser("check")
    p.add_argument("archive")
    p.add_argument("--tool", required=True)
    p.add_argument("--work", required=True)
    p.add_argument("--reference")
    p.add_argument("--allow", action="append", default=[], choices=ALLOW)
    p.add_argument("-j", "--jobs", type=int, default=8)
    args = parser.parse_args()
    if args.command == "manifest":
        entries = make_manifest(args.dir, args.out, args.jobs)
        print(counts(dict((e["path"], e) for e in entries)))
        return 0
    if args.command == "compare":
        return 1 if report("compare", load(args.reference), load(args.ours),
                           args.allow) else 0
    if args.command == "check":
        return check(args)
    parser.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main())
