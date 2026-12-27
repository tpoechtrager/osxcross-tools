# Test data for the whole tool: small .xip files with a made-up Xcode in
# them (XAR archive, pbzx stream, cpio archive), and what the tarballs of
# their SDKs must contain. The expectation is computed here from the tree
# that was made, by the rules of gen_sdk_package.sh (the shell script is not
# run: it needs a Mac or a directory tree), not by reading what the tool
# wrote.
#
#   <name>.in                  the input (the .xip file)
#   <name>.<tarball>.expect    the expected entries of a tarball (see
#                              check-tar.py), for each tarball that
#                              "-p all" makes
#   <name>.plan                the names of the tarballs of "-p all", one on
#                              each line, and "macos <name>" lines for --list
#
# The cpio archives have the order of a tree (as in Xcode up to 12) or the
# order of Xcode 16 and later (all directories first, then the other entries
# sorted by name), the hard links of the .xip files (only the first link has
# the data, the others "NULLcanary" and zeros) and chunks of 4 KiB, so that
# entries cross the boundaries of chunks.

import bz2
import fnmatch
import hashlib
import lzma
import os
import random
import struct
import zlib

from . import common

DIR, FILE, LINK = "dir", "file", "symlink"
PLATFORMS = ["MacOSX", "iPhoneOS", "iPhoneSimulator", "AppleTVOS",
             "AppleTVSimulator", "WatchOS", "WatchSimulator", "XROS",
             "XRSimulator"]


class Entry:
    def __init__(self, path, kind, mode, data=b"", link="", group=None,
                 mtime=1700000000):
        self.path = path
        self.kind = kind
        self.mode = mode
        self.data = data
        self.link = link
        self.group = group
        self.mtime = mtime


class Tree:
    """The entries of a made-up Xcode, by path (no leading ./)."""

    def __init__(self):
        self.entries = {}

    def parents(self, path):
        parts = path.split("/")[:-1]
        for i in range(1, len(parts) + 1):
            p = "/".join(parts[:i])
            if p not in self.entries:
                self.entries[p] = Entry(p, DIR, 0o755)

    def dir(self, path, mode=0o755):
        self.parents(path)
        self.entries[path] = Entry(path, DIR, mode)

    def file(self, path, data, mode=0o644, group=None):
        self.parents(path)
        self.entries[path] = Entry(path, FILE, mode, data, group=group)

    def link(self, path, target):
        self.parents(path)
        self.entries[path] = Entry(path, LINK, 0o755, link=target)

    def children(self, path):
        prefix = path + "/"
        return sorted(e for e in self.entries
                      if e.startswith(prefix) and "/" not in e[len(prefix):])


def sha(data):
    return hashlib.sha256(data).hexdigest()


def blob(seed, size):
    return common.random_bytes(seed, size)


# --- the cpio archive, pbzx stream and XAR archive ---

def cpio_order(tree, order, seed):
    paths = list(tree.entries)
    if order == "sorted":
        dirs = sorted((p for p in paths if tree.entries[p].kind == DIR),
                      key=lambda p: p.split("/"))
        rest = sorted((p for p in paths if tree.entries[p].kind != DIR),
                      key=lambda p: (p.rsplit("/", 1)[-1].encode(),
                                     p.encode()))
        return dirs + rest
    rnd = random.Random(seed)
    out = []

    def walk(path):
        out.append(path)
        kids = tree.children(path)
        rnd.shuffle(kids)
        for k in kids:
            walk(k) if tree.entries[k].kind == DIR else out.append(k)

    for top in tree.children("") if False else sorted(
            p for p in paths if "/" not in p):
        walk(top) if tree.entries[top].kind == DIR else out.append(top)
    return out


def canary(size):
    return (b"NULLcanary" + bytes(size))[:size]


def cpio(tree, order="sorted", seed=1):
    out = bytearray()

    def header(name, mode, nlink, dev, ino, uid, gid, mtime, data):
        n = name.encode("utf-8") + b"\0"
        h = b"070707"
        for value, width in ((dev, 6), (ino, 6), (mode, 6), (uid, 6),
                             (gid, 6), (nlink, 6), (0, 6), (mtime, 11),
                             (len(n), 6), (len(data), 11)):
            h += ("%0*o" % (width, value)).encode("ascii")
        return h + n + data

    groups = {}
    for p, e in tree.entries.items():
        if e.group is not None:
            groups.setdefault(e.group, []).append(p)
    out += header(".", 0o040755, 3, 1, 1, 0, 80, 1700000000, b"")
    first_seen = set()
    inode = 10
    inodes = {}
    for p in cpio_order(tree, order, seed):
        e = tree.entries[p]
        if e.kind == DIR:
            mode, data, nlink = 0o040000 | e.mode, b"", 2
        elif e.kind == LINK:
            mode, data, nlink = 0o120000 | e.mode, e.link.encode(), 1
        else:
            mode, data, nlink = 0o100000 | e.mode, e.data, 1
            if e.group is not None:
                nlink = len(groups[e.group])
                if e.group in first_seen:
                    data = canary(len(e.data))
                first_seen.add(e.group)
        key = e.group if e.group is not None else p
        if key not in inodes:
            inodes[key] = inode
            inode += 1
        out += header("./" + p, mode, nlink, 1 + inodes[key] % 2,
                      inodes[key], 0, 0, e.mtime, data)
    out += header("TRAILER!!!", 0, 1, 0, 0, 0, 0, 0, b"")
    out += bytes((-len(out)) % 512)
    return bytes(out)


def pbzx(data, chunk):
    out = b"pbzx" + struct.pack(">Q", 0x01000000)
    for start in range(0, len(data), chunk):
        part = data[start:start + chunk]
        packed = lzma.compress(part, format=lzma.FORMAT_XZ,
                               check=lzma.CHECK_NONE)
        if len(packed) >= len(part):
            packed = part
        out += struct.pack(">QQ", len(part), len(packed)) + packed
    return out


def xar(content, checksum="good", toc_checksum="good", encoding="octet"):
    """The XAR archive of an .xip: Content stored, Metadata bzip2. The
    digest of the compressed table is the first 20 bytes of the heap (wrong
    with toc_checksum="bad"). With encoding="gzip" the table says that the
    Content is gzip data (it is not: the tool must refuse it unread)."""
    meta = bz2.compress(b'<?xml version="1.0"?><plist version="1.0">'
                        b"<dict/></plist>")
    heap = bytes(20 + 256)
    content_offset = len(heap)
    heap += content
    meta_offset = len(heap)
    heap += meta
    digest = hashlib.sha1(content).hexdigest()
    if checksum == "bad":
        digest = "0" * 40
    sums = ""
    if checksum != "none":
        sums = ('<extracted-checksum style="sha1">%s</extracted-checksum>'
                '<archived-checksum style="sha1">%s</archived-checksum>' %
                (digest, digest))
    toc = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?><xar><toc>'
           '<creation-time>2026-11-30T07:17:25</creation-time>'
           '<checksum style="sha1"><offset>0</offset><size>20</size>'
           '</checksum>'
           '<file id="2"><data><length>%d</length><offset>%d</offset>'
           '<size>%d</size><encoding style="application/x-bzip2"></encoding>'
           '</data><type>file</type><name>Metadata</name></file>'
           '<file id="1"><data><length>%d</length><encoding '
           'style="%s"></encoding><offset>%d</offset>'
           '<size>%d</size>%s</data><type>file</type><name>Content</name>'
           '</file></toc></xar>' %
           (len(meta), meta_offset, len(meta), len(content),
            "application/x-gzip" if encoding == "gzip"
            else "application/octet-stream", content_offset,
            len(content), sums)).encode("utf-8")
    packed = zlib.compress(toc)
    # The digest of the compressed table, at the start of the heap.
    digest_toc = hashlib.sha1(packed).digest()
    if toc_checksum == "bad":
        digest_toc = bytes(20)
    heap = digest_toc + heap[20:]
    return struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed), len(toc),
                       1) + packed + heap


# --- the expectation (gen_sdk_package.sh, for full Xcode) ---

def resolve(tree, path, depth=0):
    """The path that a path leads to when symbolic links are followed (only
    the last component can be a link here)."""
    e = tree.entries.get(path)
    if e is None or e.kind != LINK or depth > 16:
        return path
    base = path.rsplit("/", 1)[0]
    parts = (base + "/" + e.link).split("/")
    out = []
    for p in parts:
        if p == "..":
            out.pop()
        elif p != ".":
            out.append(p)
    return resolve(tree, "/".join(out), depth + 1)


def chosen_sdks(tree, app, platform):
    """[(name, physical path)] as package_sdks() chooses them."""
    sdks = "%s/Contents/Developer/Platforms/%s.platform/Developer/SDKs" % (
        app, platform)
    names = [c.rsplit("/", 1)[1] for c in tree.children(sdks)]
    prefixes = ["MacOS", "MacOSX"] if platform == "MacOSX" else [platform]
    groups = []  # [name, depth, physical]
    for prefix in prefixes:
        for d in sorted(n for n in names
                        if fnmatch.fnmatchcase(n, prefix + "[0-9]*.sdk")):
            if "Patch" in d:
                continue
            real = resolve(tree, sdks + "/" + d)
            if real not in tree.entries or tree.entries[real].kind != DIR:
                continue
            version = d[:-4]
            for strip in ("MacOSX", "MacOS", platform):
                if version.startswith(strip):
                    version = version[len(strip):]
            depth = version.count(".")
            for g in groups:
                if g[2] == real:
                    if depth > g[1]:
                        g[0], g[1] = d, depth
                    break
            else:
                groups.append([d, depth, real])
    return [(g[0], g[2]) for g in groups]


def sdk_content(tree, app, platform, name, physical):
    """The entries of the tarball: path -> (kind, sha256, link, executable)."""
    out = {name: (DIR, "-", "-", False)}
    prefix = physical + "/"
    files = {}
    for p, e in tree.entries.items():
        if p.startswith(prefix):
            rel = p[len(prefix):]
            files[rel] = e
    # The toolchain.
    toolchain = app + "/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/"
    tc = {p[len(toolchain):]: e for p, e in tree.entries.items()
          if p.startswith(toolchain)}
    adds = {}

    def copy_tree(source, target):
        """cp -rf of directory 'source' of the toolchain to 'target'."""
        adds[target] = tc[source]
        for p, e in tc.items():
            if p.startswith(source + "/"):
                adds[target + p[len(source):]] = e

    # gen_sdk_package.sh makes usr/include/c++ in every SDK. The tool makes
    # it only where it adds libc++ headers (otherwise it would be an empty
    # directory that the SDK does not have).
    adds_dirs = []
    if "usr/include/c++/v1/version" not in files:
        if "usr/lib/c++/v1" in tc and tc["usr/lib/c++/v1"].kind == DIR:
            copy_tree("usr/lib/c++/v1", "usr/include/c++/v1")
            adds_dirs.append("usr/include/c++")
        elif "usr/include/c++/v1" in tc and tc["usr/include/c++/v1"].kind == DIR:
            copy_tree("usr/include/c++/v1", "usr/include/c++/v1")
            adds_dirs.append("usr/include/c++")
    if platform == "MacOSX" and "usr/share/man" in tc:
        adds_dirs.append("usr/share/man")
        for p, e in tc.items():
            if p.startswith("usr/share/man/"):
                adds["usr/share/man/" + p[len("usr/share/man/"):]] = e
    for d in adds_dirs:
        parts = d.split("/")
        for i in range(1, len(parts) + 1):
            rel = "/".join(parts[:i])
            if rel not in files:
                files[rel] = Entry(rel, DIR, 0o755)
    for rel, e in adds.items():
        if e.kind == DIR and rel in files and files[rel].kind == DIR:
            continue  # cp keeps the directory of the SDK
        files[rel] = e
        parts = rel.split("/")[:-1]
        for i in range(1, len(parts) + 1):
            d = "/".join(parts[:i])
            if d not in files:
                files[d] = Entry(d, DIR, 0o755)
    for rel, e in files.items():
        full = name + "/" + rel
        if e.kind == DIR:
            out[full] = (DIR, "-", "-", False)
        elif e.kind == LINK:
            out[full] = (LINK, "-", e.link, False)
        else:
            out[full] = (FILE, sha(e.data), "-", bool(e.mode & 0o111))
    return out


def choose_app(tree):
    apps = sorted(p for p in tree.entries if "/" not in p
                  and p.startswith("Xcode") and p.endswith(".app"))
    plain = [a for a in apps if "beta" not in a]
    return (plain or apps)[0]


def write_expectation(m, case, tree):
    app = choose_app(tree)
    plan = []
    for platform in PLATFORMS:
        for name, physical in chosen_sdks(tree, app, platform):
            expect = sdk_content(tree, app, platform, name, physical)
            lines = ["%s\t%s\t%s\t%s\t%d" % ((p,) + v[:3] + (int(v[3]),))
                     for p, v in sorted(expect.items())]
            with open(os.path.join(m.directory,
                                   "%s.%s.expect" % (case, name)),
                      "wb") as f:
                f.write(("\n".join(lines) + "\n").encode("utf-8"))
            plan.append("%s\t%s" % (platform, name))
    with open(os.path.join(m.directory, case + ".plan"), "wb") as f:
        f.write(("\n".join(plan) + "\n").encode("utf-8"))


# --- the made-up Xcodes ---

def xcode(app="Xcode.app", version="27.3", libcxx="include"):
    """A tree with SDKs of several platforms, libc++ headers and man pages in
    the toolchain, and hard links."""
    t = Tree()
    dev = app + "/Contents/Developer"

    def sdk(platform, name, alias=None, with_libcxx=True, extra=True):
        base = "%s/Platforms/%s.platform/Developer/SDKs" % (dev, platform)
        root = base + "/" + name
        t.dir(root)
        t.file(root + "/SDKSettings.json",
               ('{"Version": "%s"}' % version).encode())
        t.file(root + "/usr/include/stdio.h",
               blob(platform + "stdio", 3000))
        t.file(root + "/usr/include/empty.h", b"")
        t.file(root + "/usr/lib/libSystem.tbd", blob(platform + "tbd", 9000))
        t.link(root + "/usr/lib/libc.tbd", "libSystem.tbd")
        t.file(root + "/usr/bin/tool", b"#!/bin/sh\n", mode=0o755)
        t.file(root + "/System/Library/big.bin",
               blob(platform + "big", 70000))
        t.file(root + "/.top-dot-file", b"dot at the top of the SDK\n")
        t.file(root + "/usr/include/.dot-inside", b"dot inside\n")
        # The same file in every SDK is a hard link, whose first link (in
        # the stream) has the data.
        t.file(root + "/usr/include/shared.h", blob("shared", 5000),
               group="shared.h")
        if with_libcxx:
            t.file(root + "/usr/include/c++/v1/version",
                   b"// libc++ of the SDK\n", group="version")
            t.file(root + "/usr/include/c++/v1/vector",
                   b"// vector of the SDK " + platform.encode())
        for a in alias or []:
            t.link(base + "/" + a, name)

    sdk("MacOSX", "MacOSX.sdk", ["MacOSX" + version + ".sdk", "MacOSX27.sdk"])
    t.file(dev + "/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/"
           "usr/share/man/man1/vmmap.1", b"man page of the SDK\n")
    t.file(dev + "/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/"
           "usr/share/man/man1/atos.1", b"atos man page\n", group="atos.1")
    t.file(dev + "/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/"
           "usr/share/man/man3/printf.3", b"printf man page\n")
    sdk("iPhoneOS", "iPhoneOS.sdk", ["iPhoneOS" + version + ".sdk"],
        with_libcxx=False)
    sdk("iPhoneSimulator", "iPhoneSimulator.sdk",
        ["iPhoneSimulator" + version + ".sdk"])
    sdk("AppleTVOS", "AppleTVOS.sdk", ["AppleTVOS" + version + ".sdk"])
    sdk("WatchOS", "WatchOS.sdk")  # no alias: not packaged
    t.dir(dev + "/Platforms/MacOSX.platform/Developer/SDKs/DriverKit20.4.sdk")
    t.file(dev + "/Platforms/MacOSX.platform/Developer/SDKs/DriverKit20.4.sdk"
           "/x", b"x")
    # Not a platform that is asked for.
    t.file(dev + "/Platforms/DriverKit.platform/Developer/SDKs/DriverKit.sdk/"
           "SDKSettings.json", b"{}")
    # The toolchain.
    tc = dev + "/Toolchains/XcodeDefault.xctoolchain"
    if libcxx in ("include", "both"):
        t.dir(tc + "/usr/include/c++/v1")
        t.file(tc + "/usr/include/c++/v1/vector", b"// vector of the toolchain")
        t.file(tc + "/usr/include/c++/v1/__config", b"// config\n")
        t.file(tc + "/usr/include/c++/v1/ext/hash_map", b"// hash_map\n")
        t.link(tc + "/usr/include/c++/v1/array.h", "__config")
    if libcxx in ("lib", "both"):
        t.dir(tc + "/usr/lib/c++/v1")
        t.file(tc + "/usr/lib/c++/v1/vector", b"// vector of lib/c++/v1")
        t.file(tc + "/usr/lib/c++/v1/__xcode5", b"// xcode 5\n")
    t.file(tc + "/usr/share/man/man1/ls.1", b"ls man page\n")
    t.file(tc + "/usr/share/man/man1/vmmap.1", b"man page of the toolchain\n")
    t.file(tc + "/usr/share/man/man1/atos.1", b"atos man page\n",
           group="atos.1")
    t.file(tc + "/usr/share/man/man5/new.5", b"a man section that the SDK "
           b"does not have\n")
    t.file(dev + "/usr/share/man/man1/atos.1", b"atos man page\n",
           group="atos.1")
    t.file(dev + "/usr/bin/other", b"not for the SDKs\n")
    t.file(app + "/Contents/Info.plist", b"<plist/>")
    return t


def unsafe():
    """An Xcode with a path in an SDK that leaves it (a '..' component)."""
    t = xcode()
    t.file("Xcode.app/Contents/Developer/Platforms/MacOSX.platform/"
           "Developer/SDKs/MacOSX.sdk/usr/include/../../../../escape",
           b"outside")
    return t


def unsafe_toolchain():
    """An Xcode with a path of the toolchain that would leave the SDK it is
    added to."""
    t = xcode()
    t.file("Xcode.app/Contents/Developer/Toolchains/"
           "XcodeDefault.xctoolchain/usr/include/c++/v1/../../../../escape",
           b"outside")
    return t


def long_link(where):
    """An Xcode with a symbolic link whose target is longer than the tool
    reads: an alias in the SDKs directory, a link inside an SDK, or a link
    of the toolchain that goes into the SDKs."""
    t = xcode()
    dev = "Xcode.app/Contents/Developer"
    path = {
        "alias": dev + "/Platforms/MacOSX.platform/Developer/SDKs/"
                 "MacOSX99.sdk",
        "inner": dev + "/Platforms/MacOSX.platform/Developer/SDKs/"
                 "MacOSX.sdk/usr/lib/long.dylib",
        "toolchain": dev + "/Toolchains/XcodeDefault.xctoolchain/usr/share/"
                     "man/man1/long.1",
    }[where]
    t.link(path, "x" * 5000)
    return t


def flood():
    """An Xcode with more SDK directories than the tool handles (64)."""
    t = xcode()
    for i in range(70):
        t.dir("Xcode.app/Contents/Developer/Platforms/iPhoneOS.platform/"
              "Developer/SDKs/iPhoneOS%d.0.sdk" % i)
    return t


def cases():
    """The made-up Xcodes: [(case, tree, order, chunk, checksum, expect,
    seed)]. The disk images use the same trees."""
    out = []

    def make(case, tree, order="sorted", chunk=4096, checksum="good",
             expect=True, seed=1):
        out.append((case, tree, order, chunk, checksum, expect, seed))

    make("sorted", xcode(), "sorted")
    make("tree", xcode(), "tree")
    make("tree-seed2", xcode(), "tree", seed=2)
    make("chunk-512", xcode(), "sorted", chunk=512)
    make("one-chunk", xcode(), "sorted", chunk=1 << 24)
    make("toolchain-lib", xcode(libcxx="lib"), "sorted")
    make("toolchain-both", xcode(libcxx="both"), "tree")
    make("toolchain-none", xcode(libcxx="none"), "sorted")
    make("beta-only", xcode("Xcode-beta.app"), "sorted")

    both = xcode("Xcode.app", "27.3")
    other = xcode("Xcode-beta.app", "28.0")
    for p, e in other.entries.items():
        both.entries[p] = e
    make("beta-and-release", both, "tree")
    make("checksum-none", xcode(), "sorted", checksum="none")
    make("checksum-wrong", xcode(), "sorted", checksum="bad", expect=False)

    # Names and aliases of SDKs.
    t = xcode()
    base = "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/" \
        "Developer/SDKs"
    # A physical directory with a version and a link without one (older
    # Xcode), and a link to a link.
    del_paths = [p for p in t.entries if p.startswith(base + "/MacOSX.sdk")]
    moved = {}
    for p in del_paths:
        moved[p.replace(base + "/MacOSX.sdk", base + "/MacOSX10.14.sdk")] = \
            t.entries.pop(p)
    for p, e in moved.items():
        e.path = p
        t.entries[p] = e
    for p in [p for p in t.entries if p in (base + "/MacOSX27.3.sdk",
                                            base + "/MacOSX27.sdk")]:
        del t.entries[p]
    t.link(base + "/MacOSX.sdk", "MacOSX10.14.sdk")
    t.link(base + "/MacOSX10.sdk", "MacOSX.sdk")
    t.dir(base + "/MacOSX10.14.Patch.sdk")
    t.file(base + "/MacOSX10.14.Patch.sdk/x", b"patch")
    t.link(base + "/MacOSX10.14.1.sdk", "MacOSX10.14.sdk")
    t.link(base + "/MacOS10.9.sdk", "MacOSX10.14.sdk")
    t.dir(base + "/MacOSX10.15.sdk")
    t.file(base + "/MacOSX10.15.sdk/usr/include/stdio.h", b"10.15")
    make("names", t, "tree")

    # A file that does not compress, larger than a block at level 0 (the
    # blocks go to the encoders while the Xcode is read) and than the 4 MiB
    # that a disk image reads ahead.
    t = xcode()
    t.file("Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/"
           "SDKs/MacOSX.sdk/usr/lib/big.bin", blob(7, 5 << 20))
    make("big", t, "sorted")

    # No SDK of macOS at all.
    t = xcode()
    for p in [p for p in t.entries if "/MacOSX.platform/" in p]:
        del t.entries[p]
    make("no-macos", t, "sorted")
    return out


def write(directory):
    m = common.Manifest(directory)

    for case, tree, order, chunk, checksum, expect, seed in cases():
        data = cpio(tree, order, seed)
        m.add(case, "xip", xar(pbzx(data, chunk), checksum), b"")
        if expect:
            write_expectation(m, case, tree)

    # The checksum of the table of contents is wrong.
    m.add("toc-checksum-wrong", "xip",
          xar(pbzx(cpio(xcode(), "sorted", 1), 4096), "good", "bad"), b"")

    # Damaged inputs that the pipeline must refuse (tests/extract/xip.cpp).
    raw = cpio(xcode(), "sorted", 1)
    m.add("content-encoded", "xip", xar(pbzx(raw, 4096), encoding="gzip"),
          b"")
    m.add("no-chunks", "xip", xar(pbzx(b"", 4096)), b"")
    # The trailer and the padding are cut off.
    m.add("cpio-no-end", "xip",
          xar(pbzx(raw[:raw.index(b"TRAILER!!!") - 76], 4096)), b"")
    # The archive ends in the data of an entry.
    m.add("cpio-cut", "xip", xar(pbzx(raw[:len(raw) // 2], 4096)), b"")
    # Content that is not a pbzx stream, and an archive that ends inside the
    # Content.
    m.add("content-not-pbzx", "xip", xar(b"this is not a pbzx stream" * 20),
          b"")
    whole = xar(pbzx(raw, 4096))
    m.add("xar-truncated", "xip", whole[:len(whole) // 2], b"")
    # More SDK directories than the tool handles (64).
    m.add("sdk-flood", "xip", xar(pbzx(cpio(flood(), "sorted", 1), 4096)),
          b"")

    # A symbolic link with a target of 5000 bytes.
    for where in ("alias", "inner", "toolchain"):
        m.add("link-long-" + where, "xip",
              xar(pbzx(cpio(long_link(where), "sorted", 1), 4096)), b"")

    # A path that leaves the SDK.
    m.add("path-dotdot", "xip", xar(pbzx(cpio(unsafe(), "sorted", 1), 4096)),
          b"")
    m.add("path-dotdot-toolchain", "xip",
          xar(pbzx(cpio(unsafe_toolchain(), "sorted", 1), 4096)), b"")

    m.close()
