# Test data for .dmg input with Command Line Tools: disk images with an HFS+
# volume that holds "Command Line Tools.pkg", a flat installer package (XAR
# archive whose table of contents has a directory for each package, with its
# Payload, as Apple's has), with SDKs of macOS, made-up executables with the
# libc++ headers, and the old layouts without an SDK. What the tarballs must
# contain is the expectation of the made-up Xcode of the same tree
# (fixtures/xip.py), which has the SDKs in Platforms/MacOSX.platform and the
# libc++ headers in the toolchain; a payload has them in
# Library/Developer/CommandLineTools/SDKs and .../usr/include/c++/v1.
#
#   <name>.in                  the .dmg
#   <name>.<tarball>.expect    the expected entries of a tarball (check-tar.py)
#   <name>.plan                the names of the tarballs ("MacOSX<TAB>name")

import bz2
import gzip
import hashlib
import os
import struct
import zlib

from . import common, dmg, hfsplus, pbzx, xip

APP = "Xcode.app/Contents/Developer"
SDKS = APP + "/Platforms/MacOSX.platform/Developer/SDKs"
TOOLCHAIN = APP + "/Toolchains/XcodeDefault.xctoolchain"
CLT = "Library/Developer/CommandLineTools"


def odc(entries):
    """An odc cpio archive. Entries: (path, kind, mode, data, link, ino,
    nlink); every hard link has its data."""
    out = bytearray()

    def header(name, mode, ino, nlink, data):
        n = name.encode("utf-8") + b"\0"
        h = b"070707"
        for value, width in ((1, 6), (ino, 6), (mode, 6), (0, 6), (0, 6),
                             (nlink, 6), (0, 6), (1700000000, 11),
                             (len(n), 6), (len(data), 11)):
            h += ("%0*o" % (width, value)).encode("ascii")
        return h + n + data

    for path, kind, mode, data, link, ino, nlink in entries:
        # A path that starts with "/" is written as it is, absolute.
        name = path if path.startswith("/") else "./" + path
        if kind == xip.DIR:
            out += header(name, 0o040000 | mode, ino, 2, b"")
        elif kind == xip.LINK:
            out += header(name, 0o120000 | mode, ino, 1, link.encode())
        else:
            out += header(name, 0o100000 | mode, ino, nlink, data)
    out += header("TRAILER!!!", 0, 0, 1, b"")
    out += bytes((-len(out)) % 512)
    return bytes(out)


def newc(entries):
    """A newc cpio archive of the entries of odc(). The data of a file with
    several links is with the last link in the archive, as cpio -o -H newc
    writes it, and the others have size 0."""
    last = {}
    for i, (path, kind, mode, data, link, ino, nlink) in enumerate(entries):
        if kind == xip.FILE and nlink > 1:
            last[ino] = i
    out = bytearray()

    def pad(n):
        return bytes((-n) % 4)

    def header(name, mode, ino, nlink, data):
        n = name.encode("utf-8") + b"\0"
        h = b"070701"
        for value in (ino, mode, 0, 0, nlink, 1700000000, len(data), 1, 0,
                      0, 0, len(n), 0):
            h += ("%08x" % value).encode("ascii")
        h += n
        h += pad(len(h))
        return h + data + pad(len(data))

    for i, (path, kind, mode, data, link, ino, nlink) in enumerate(entries):
        name = path if path.startswith("/") else "./" + path
        if kind == xip.DIR:
            out += header(name, 0o040000 | mode, ino, 2, b"")
        elif kind == xip.LINK:
            out += header(name, 0o120000 | mode, ino, 1, link.encode())
        else:
            if nlink > 1 and last[ino] != i:
                data = b""
            out += header(name, 0o100000 | mode, ino, nlink, data)
    out += header("TRAILER!!!", 0, 0, 1, b"")
    return bytes(out)


def entries_of(paths, tree, strip, new, first_ino):
    """The payload entries for the paths of 'tree' below 'strip', moved to
    'new', parents first (as cpio -o would list a tree)."""
    out = []
    inodes = {}
    for p in sorted(paths):
        e = tree.entries[p]
        rest = p[len(strip):]
        if e.group is not None:
            ino = inodes.setdefault(e.group, first_ino + len(inodes))
            nlink = sum(1 for x in tree.entries.values()
                        if x.group == e.group)
        else:
            ino = first_ino + 1000 + len(out)
            nlink = 1
        out.append((new + rest, e.kind, e.mode, e.data, e.link, ino, nlink))
    return out


def directory_chain(path):
    parts = path.split("/")
    return [("/".join(parts[:i]), xip.DIR, 0o755, b"", "", 0, 2)
            for i in range(1, len(parts) + 1)]


def payload_of(cpio, fmt, chunk=4096):
    if fmt == "pbzx":
        return pbzx.stream(pbzx.chunk_bytes(cpio, chunk))
    if fmt == "gzip":
        return gzip.compress(cpio)
    if fmt == "bzip2":
        return bz2.compress(cpio)
    raise ValueError(fmt)


def xar_package(packages, damaged=None, checksums=True, style="sha1",
                short=False, upper=False):
    """A flat package: 'packages' is [(name, {member: bytes})]. The table
    has a directory for each package; with the name None the members are
    in the root of the table, as in a package of its own."""
    heap = bytes(20)
    files = ""
    ident = 1
    for name, members in packages:
        if name is not None:
            files += '<file id="%d"><name>%s</name><type>directory</type>' % (
                ident, name)
            ident += 1
        for member, data in members.items():
            offset = len(heap)
            digest = hashlib.sha1(data).hexdigest()
            if damaged == (name, member):
                digest = "0" * 40
            if short:
                digest = digest[:-1]
            if upper:
                digest = digest.upper()
            sums = ""
            if checksums:
                sums = ('<archived-checksum style="%s">%s'
                        '</archived-checksum><extracted-checksum '
                        'style="%s">%s</extracted-checksum>' %
                        (style, digest, style, digest))
            files += ('<file id="%d"><name>%s</name><type>file</type><data>'
                      '<length>%d</length><offset>%d</offset><size>%d</size>'
                      '<encoding style="application/octet-stream"/>%s'
                      '</data></file>' %
                      (ident, member, len(data), offset, len(data), sums))
            ident += 1
            heap += data
        if name is not None:
            files += "</file>"
    toc = ('<?xml version="1.0" encoding="UTF-8"?><xar><toc>'
           '<creation-time>2026-11-30T07:17:25</creation-time>'
           '<checksum style="sha1"><offset>0</offset><size>20</size>'
           '</checksum>%s</toc></xar>' % files).encode("utf-8")
    packed = zlib.compress(toc)
    heap = hashlib.sha1(packed).digest() + heap[20:]
    return struct.pack(">4sHHQQI", b"xar!", 28, 1, len(packed), len(toc),
                       1) + packed + heap


def image(files, name="Command Line Developer Tools"):
    """A disk image with HFS+ volume: files is {path: bytes}."""
    b = hfsplus.Builder()
    b.volume_name = name
    dirs = set()
    for path in files:
        parts = path.split("/")[:-1]
        for i in range(1, len(parts) + 1):
            dirs.add("/".join(parts[:i]))
    for d in sorted(dirs):
        b.add(d, "dir", mode=0o755, mtime=1700000000)
    for path in sorted(files):
        b.add(path, "file", content=files[path], mode=0o644,
              mtime=1700000000)
    return dmg.image_of(b.build())


# --- the made-up Command Line Tools

def base_tree(libcxx_in_sdk, two=False):
    """The SDKs of macOS and the libc++ of the tools, in an Xcode tree (which
    gives the expectation)."""
    t = xip.Tree()

    def sdk(name, version, with_libcxx):
        root = SDKS + "/" + name
        t.dir(root)
        t.file(root + "/SDKSettings.plist", b"<plist>" + version.encode())
        t.file(root + "/usr/include/stdio.h",
               common.random_bytes("stdio" + name, 3000))
        t.file(root + "/usr/include/empty.h", b"")
        t.file(root + "/usr/lib/libSystem.tbd",
               common.random_bytes("tbd" + name, 9000))
        t.link(root + "/usr/lib/libc.tbd", "libSystem.tbd")
        t.file(root + "/usr/bin/tool", b"#!/bin/sh\n", mode=0o755)
        t.file(root + "/System/Library/big.bin",
               common.random_bytes("big" + name, 40000))
        t.file(root + "/.top-dot-file", b"dot\n")
        # Hard links with the data in every link, in this SDK only.
        t.file(root + "/usr/include/a.h", common.random_bytes("a", 5000),
               group="a.h-" + name)
        t.file(root + "/usr/include/b.h", common.random_bytes("a", 5000),
               group="a.h-" + name)
        if with_libcxx:
            t.file(root + "/usr/include/c++/v1/version", b"// libc++\n")
            t.file(root + "/usr/include/c++/v1/vector", b"// vector " +
                   name.encode())
        else:
            t.file(root + "/usr/include/c++/4.2.1/vector", b"// old")

    if two:
        sdk("MacOSX10.15.sdk", "10.15", libcxx_in_sdk)
        sdk("MacOSX10.14.sdk", "10.14", False)
        t.link(SDKS + "/MacOSX.sdk", "MacOSX10.15.sdk")
    else:
        sdk("MacOSX.sdk", "10.14", libcxx_in_sdk)
        t.link(SDKS + "/MacOSX10.14.sdk", "MacOSX.sdk")
    tc = TOOLCHAIN + "/usr/include/c++/v1"
    t.dir(tc)
    t.file(tc + "/vector", b"// vector of the tools")
    t.file(tc + "/__config", b"// config\n")
    t.file(tc + "/ext/hash_map", b"// hash_map\n")
    t.link(tc + "/array.h", "__config")
    return t


def sdk_packages(tree, fmt, chunk, twin_alias=True):
    """[(package name, payload)] for the SDKs of the tree: a package for
    each physical directory with its alias, and for an alias of another
    package a package with the directory chain and the link (the alias of
    one SDK is repeated in a second package, as 10.13 does)."""
    names = {}
    physical = [p for p, e in tree.entries.items()
                if p.startswith(SDKS + "/") and e.kind == xip.DIR and
                "/" not in p[len(SDKS) + 1:]]
    links = [p for p, e in tree.entries.items()
             if p.startswith(SDKS + "/") and e.kind == xip.LINK and
             "/" not in p[len(SDKS) + 1:]]
    packages = []
    ino = 10
    for i, d in enumerate(sorted(physical)):
        paths = [p for p in tree.entries if p == d or p.startswith(d + "/")]
        own_links = [l for l in links
                     if xip.resolve(tree, l) == d and
                     l.rsplit("/", 1)[1] != "MacOSX.sdk"]
        entries = directory_chain(CLT + "/SDKs")
        entries += entries_of(paths + own_links, tree, SDKS,
                              CLT + "/SDKs", ino)
        ino += 100000
        packages.append(("CLTools_SDK_%d.pkg" % i,
                         payload_of(odc(entries), fmt, chunk)))
    # The alias MacOSX.sdk and a link that is repeated.
    alias = [l for l in links if l.endswith("/MacOSX.sdk")]
    for n, l in enumerate(alias):
        entries = directory_chain(CLT + "/SDKs") + entries_of(
            [l], tree, SDKS, CLT + "/SDKs", 1)
        packages.append(("CLTools_macOS_SDK.pkg",
                         payload_of(odc(entries), fmt, chunk)))
    if twin_alias and links:
        l = sorted(links)[0]
        entries = directory_chain(CLT + "/SDKs") + entries_of(
            [l], tree, SDKS, CLT + "/SDKs", 1)
        packages.append(("CLTools_macOS_SDK_Remove_1013.pkg",
                         payload_of(odc(entries), fmt, chunk)))
    return packages


def executables(tree, fmt, chunk, with_libcxx=True):
    tc = TOOLCHAIN + "/usr/include/c++/v1"
    paths = [p for p in tree.entries if p == tc or p.startswith(tc + "/")]
    entries = directory_chain(CLT + "/usr/bin")
    entries.append((CLT + "/usr/bin/clang", xip.FILE, 0o755,
                    common.random_bytes("clang", 30000), "", 7, 1))
    entries.append((CLT + "/usr/bin/clang++", xip.LINK, 0o755, b"", "clang",
                    8, 1))
    entries += directory_chain(CLT + "/usr/share/man/man1")
    entries.append((CLT + "/usr/share/man/man1/ls.1", xip.FILE, 0o644,
                    b"a man page that the SDK does not get\n", "", 9, 1))
    if with_libcxx:
        entries += directory_chain(CLT + "/usr/include/c++")
        entries += entries_of(paths, tree, tc, CLT + "/usr/include/c++/v1",
                              500)
    return ("CLTools_Executables.pkg", payload_of(odc(entries), fmt, chunk))


def markers(fmt):
    entries = directory_chain("private/tmp") + [
        ("private/tmp/.0123abcd", xip.FILE, 0o644, b"", "", 3, 1)]
    return [("CLTools_macOS_DevSDK_Remove_1010.pkg",
             payload_of(odc(entries), fmt, 4096))]


def write_pkg_case(m, case, packages, tree, damaged=None, expect=True,
                   loose=False, **table):
    """The image of a flat package with a directory for each package, or
    with 'loose' of one flat package for each of them in the root of the
    volume, as the tools for macOS 10.13 are."""
    members = [(name, {"Payload": data, "PackageInfo": b"<pkg-info/>",
                       "Bom": b"BOMStore"}) for name, data in packages]
    if loose:
        files = {"ChecksumInfo.plist": b"<plist/>",
                 "AdminInfo.plist": b"<plist/>",
                 "061-0.English.dist": b"<installer-gui-script/>"}
        for name, member in members:
            bad = (None, "Payload") if damaged == (name, "Payload") else None
            files[name] = xar_package([(None, member)], bad)
            files[name.replace(".pkg", ".pkm")] = b"pkm"
    else:
        pkg = xar_package(members, damaged, **table)
        files = {"Command Line Developer Tools/Command Line Tools.pkg": pkg,
                 "Command Line Developer Tools/.DS_Store":
                 b"\0\0\0\1Bud1"}
    m.add(case, "dmg", image(files), b"")
    if expect:
        xip.write_expectation(m, case, tree)


def write(directory):
    m = common.Manifest(directory)

    # Mojave style: the SDK is the directory MacOSX.sdk with an alias; the
    # libc++ headers come from the tools.
    t = base_tree(False)
    sdks = sdk_packages(t, "pbzx", 4096)
    write_pkg_case(m, "clt-mojave",
                   markers("pbzx") + sdks +
                   [executables(t, "pbzx", 4096)], t)

    # Two SDKs and an alias that points to one of them; one has libc++
    # headers, the other not.
    t = base_tree(True, two=True)
    sdks = sdk_packages(t, "pbzx", 3000)
    write_pkg_case(m, "clt-two-sdks",
                   sdks + [executables(t, "pbzx", 8192)], t)

    # Every SDK has its libc++ headers: the package of the tools is not read
    # (here it is not even a payload that decodes).
    t = base_tree(True)
    sdks = sdk_packages(t, "pbzx", 4096)
    junk = ("CLTools_Executables.pkg", pbzx.stream(
        [(10, b"not xz data", False)]))
    write_pkg_case(m, "clt-libcxx-in-sdk", sdks + [junk], t)

    # No package of the tools: the libc++ headers are not added, and this is
    # not an error.
    t = base_tree(False)
    sdks = sdk_packages(t, "pbzx", 4096)
    t2 = base_tree(False)
    for p in [p for p in t2.entries if p.startswith(TOOLCHAIN)]:
        del t2.entries[p]
    write_pkg_case(m, "clt-no-executables", sdks, t2)

    # An image without an SDK (Xcode 6.3.1, 7.3.1): the packages install
    # into /usr, the payloads are gzip.
    t = base_tree(False)
    dev = [("System/Library/Frameworks/Foo.framework/Headers/foo.h",
            xip.FILE, 0o644, b"// foo\n", "", 20, 1),
           ("usr/include/stdio.h", xip.FILE, 0o644, b"// stdio\n", "", 21, 1)]
    dev = directory_chain("usr/include") + dev
    exe = executables(t, "gzip", 4096)
    write_pkg_case(m, "clt-no-sdk",
                   [("DevSDK_OSX1011.pkg",
                     payload_of(odc(dev), "gzip")), exe], t, expect=False)

    # The tools for macOS 10.13: a flat package for each part in the root of
    # the volume (the DevSDK package installs headers into /usr and is not
    # read), the payloads as before.
    t = base_tree(False)
    sdks = sdk_packages(t, "pbzx", 4096)
    dev = directory_chain("usr/include") + [
        ("usr/include/stdio.h", xip.FILE, 0o644, b"// stdio\n", "", 20, 1)]
    parts = sdks + [executables(t, "pbzx", 4096),
                    ("DevSDK_macOS1013_Public.pkg",
                     payload_of(odc(dev), "pbzx", 4096))]
    write_pkg_case(m, "clt-loose", parts, t, loose=True)
    write_pkg_case(m, "clt-loose-damaged", parts, t, loose=True,
                   damaged=(sdks[0][0], "Payload"))

    # The same for the tools of Xcode 8.0 and 8.1: the payloads are pbzx, but
    # have headers in /usr and no SDK.
    exe = executables(t, "pbzx", 4096)
    write_pkg_case(m, "clt-pbzx-no-sdk",
                   [("DevSDK_OSX1012.pkg", payload_of(odc(dev), "pbzx", 4096)),
                    exe], t, expect=False)

    # The wrong SHA-1 of an SDK package.
    t = base_tree(False)
    sdks = sdk_packages(t, "pbzx", 4096)
    write_pkg_case(m, "clt-damaged", sdks + [executables(t, "pbzx", 4096)],
                   t, damaged=(sdks[0][0], "Payload"))

    # Checksums in capitals, none at all, and ones that are not a SHA-1.
    t = base_tree(False)
    packages = sdk_packages(t, "pbzx", 4096) + [executables(t, "pbzx", 4096)]
    write_pkg_case(m, "clt-upper", packages, t, upper=True)
    write_pkg_case(m, "clt-no-checksums", packages, t, checksums=False)
    write_pkg_case(m, "clt-short-checksums", packages, t, short=True)

    # A second SDK package that does not decode, and one whose chunk declares
    # far more stored bytes than data.
    sdks = sdk_packages(t, "pbzx", 4096)
    for case, chunks in (("clt-broken-payload", [(10, b"not xz data", False)]),
                         ("clt-big-chunk", [(10, bytes(100000), False)])):
        write_pkg_case(m, case,
                       sdks + [("CLTools_SDK_9.pkg", pbzx.stream(chunks))], t,
                       expect=False)

    # The package of the tools does not decode, but the SDK needs its libc++
    # headers.
    t = base_tree(False)
    write_pkg_case(m, "clt-broken-tools",
                   sdk_packages(t, "pbzx", 4096) + [junk], t, expect=False)

    # An image of 2012: an .mpkg (a XAR without payloads) and the packages in
    # a directory.
    mpkg = xar_package([("Resources", {"Distribution": b"<installer/>"})])
    dev = payload_of(odc(directory_chain("usr/include")), "bzip2")
    files = {"Command Line Tools/Command Line Tools.mpkg": mpkg,
             "Command Line Tools/Packages/DevSDK.pkg": xar_package(
                 [("", {"Payload": dev})]),
             "Command Line Tools/Packages/clang.pkg": xar_package(
                 [("", {"Payload": payload_of(
                     odc(directory_chain("usr/lib/c++/v1")), "gzip")})])}
    m.add("clt-2012", "dmg", image(files, "Command Line Tools"), b"")

    # An Xcode image with an .mpkg named like the old ones is not a Command
    # Line Tools image: no "Command Line Tools" package.
    files = {"Xcode Tools/Xcode Tools.mpkg": mpkg,
             "Xcode Tools/Packages/DevSDK.pkg": b"x"}
    m.add("not-clt", "dmg", image(files, "Xcode and iOS SDK"), b"")
    m.close()
