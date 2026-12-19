# Test data for the disk images of Xcode 1 and 2: SDK packages that are
# bundles, with the SDK in a gzip stream of an odc cpio archive
# (Contents/Archive.pax.gz). What the tarballs must contain is the expectation
# of the made-up Xcode of the same tree (fixtures/xip.py); an Xcode of this age
# has no toolchain with libc++ headers or manual pages.
#
#   <name>.in                  the .dmg
#   <name>.<tarball>.expect    the expected entries of a tarball (check-tar.py)
#   <name>.plan                the names of the tarballs ("MacOSX<TAB>name")

import gzip

from . import clt, common, dmg, hfsplus, xip

SDKS = clt.SDKS


def sdk_tree(names, links=()):
    """A tree with the SDKs of macOS 'names' (the first has a link of each
    name in 'links' pointing at it), without a toolchain."""
    t = xip.Tree()
    for name in names:
        root = SDKS + "/" + name
        t.dir(root)
        t.file(root + "/usr/include/stdio.h",
               common.random_bytes("stdio" + name, 3000))
        t.file(root + "/usr/include/empty.h", b"")
        t.file(root + "/usr/lib/libSystem.B.dylib",
               common.random_bytes("lib" + name, 40000), mode=0o755)
        t.link(root + "/usr/lib/libSystem.dylib", "libSystem.B.dylib")
        t.file(root + "/Developer/Headers/CFMCarbon/fp.h",
               common.random_bytes("fp" + name, 700))
        t.file(root + "/System/Library/big.bin",
               common.random_bytes("big" + name, 90000))
        t.file(root + "/.dot", b"dot\n")
        # Hard links with the data in every link (odc).
        t.file(root + "/usr/include/a.h", common.random_bytes("a", 500),
               group="a.h-" + name)
        t.file(root + "/usr/include/b.h", common.random_bytes("a", 500),
               group="a.h-" + name)
    for link in links:
        t.link(SDKS + "/" + link, names[0])
    return t


def archive_of(tree, sdk_name, root, damage=False, extra=(), fmt="odc",
               skip=()):
    """Archive.pax.gz of one SDK: the directories above it, the SDK, and the
    links to it; 'root' is where the SDKs directory is in the archive.
    'extra' are more entries (path, kind, mode, data, link, inode, links);
    the paths of the SDK in 'skip' (below its directory) are not written from
    the tree. The archive is odc, or newc with the data of a file with
    several links in the last link."""
    d = SDKS + "/" + sdk_name
    paths = [p for p in tree.entries if (p == d or p.startswith(d + "/")) and
             p[len(d) + 1:] not in skip]
    links = [p for p, e in tree.entries.items()
             if p.startswith(SDKS + "/") and e.kind == xip.LINK and
             "/" not in p[len(SDKS) + 1:] and xip.resolve(tree, p) == d]
    entries = clt.directory_chain(root)
    entries += clt.entries_of(paths + links, tree, SDKS, root, 10)
    entries += list(extra)
    cpio = clt.newc(entries) if fmt == "newc" else clt.odc(entries)
    data = gzip.compress(cpio, 6)
    if damage:
        # The CRC-32 of the stream.
        data = data[:-8] + bytes([data[-8] ^ 1]) + data[-7:]
    return data


def volume(names, tree, nested=False, root="Developer/SDKs", damage=None,
           extras=None, fmt="odc", skip=()):
    """The HFS+ volume of a DVD: the SDK package of each SDK in
    'names' = [(package, sdk)], and packages that are not SDKs."""
    b = hfsplus.Builder()
    b.volume_name = "Xcode Tools"
    base = "Packages/Packages" if nested else "Packages"
    b.add("Packages", "dir")
    if nested:
        b.add(base, "dir")
    for package, sdk in names:
        pkg = base + "/" + package
        b.add(pkg, "dir")
        b.add(pkg + "/Contents", "dir")
        b.add(pkg + "/Contents/Info.plist", "file", content=b"<plist/>")
        b.add(pkg + "/Contents/Archive.pax.gz", "file",
              content=archive_of(tree, sdk, root, damage == package,
                                 (extras or {}).get(package, ()), fmt,
                                 skip))
    # Packages that are not SDKs of macOS: another package, and a patch.
    for other in ("DevSDK.pkg", "MacOSX10.3.Patch.pkg"):
        b.add(base + "/" + other, "dir")
        b.add(base + "/" + other + "/Contents", "dir")
        b.add(base + "/" + other + "/Contents/Archive.pax.gz", "file",
              content=gzip.compress(clt.odc(
                  clt.directory_chain("Developer/SDKs/MacOSX10.9.sdk")), 6))
    b.add("About Xcode Tools.pdf", "file", content=b"%PDF")
    return dmg.image_of(b.build())


def write(directory):
    m = common.Manifest(directory)
    names = [("MacOSX10.2.8.pkg", "MacOSX10.2.8.sdk"),
             ("MacOSX10.3.9.pkg", "MacOSX10.3.9.sdk"),
             ("MacOSX10.4.Universal.pkg", "MacOSX10.4u.sdk")]
    t = sdk_tree([s for _, s in names], links=["MacOSX10.2.sdk"])
    # The packages of Xcode 2.4 and the layout of Xcode 2.5.
    m.add("oldxcode-2", "dmg", volume(names, t), b"")
    xip.write_expectation(m, "oldxcode-2", t)
    m.add("oldxcode-25", "dmg",
          volume(names, t, nested=True, root="SDKs"), b"")
    xip.write_expectation(m, "oldxcode-25", t)
    m.add("oldxcode-damaged", "dmg",
          volume(names, t, damage="MacOSX10.3.9.pkg"), b"")
    # The archive in the newc format, which has the data of a file with several
    # links in the last link (the hard links of an SDK are the same as above).
    m.add("oldxcode-newc", "dmg", volume(names, t, fmt="newc"), b"")
    xip.write_expectation(m, "oldxcode-newc", t)

    # Hard links in every convention, in the SDK 10.3.9: the data with the
    # first link, with the last, with a link outside the SDK (before and
    # after the links in it), empty linked files. In odc archives with the
    # data where the convention says; the newc archive has all links with
    # data in the list and gets the data with the last.
    t3 = sdk_tree([s for _, s in names], links=["MacOSX10.2.sdk"])
    inc = "usr/include/"
    contents = {k: common.random_bytes("link-" + k, 700 + 50 * i)
                for i, k in enumerate(["first", "last", "out", "out2"])}
    members = [("first-a.h", "first"), ("first-b.h", "first"),
               ("last-a.h", "last"), ("last-b.h", "last"),
               ("out-a.h", "out"), ("out-b.h", "out"), ("out2-a.h", "out2")]
    for name, key in members:
        t3.file(SDKS + "/MacOSX10.3.9.sdk/" + inc + name, contents[key])
    for name in ("empty-a.h", "empty-b.h"):
        t3.file(SDKS + "/MacOSX10.3.9.sdk/" + inc + name, b"")
    skip = set(inc + n for n, _ in members) | {inc + "empty-a.h",
                                               inc + "empty-b.h"}
    base = "Developer/SDKs/MacOSX10.3.9.sdk/" + inc
    other = "Developer/Documentation/"

    def link(path, data, ino, nlink):
        return (path, xip.FILE, 0o644, data, "", ino, nlink)

    mixed = [
        link(base + "first-a.h", contents["first"], 910, 2),
        link(base + "first-b.h", b"", 910, 2),
        link(base + "last-a.h", b"", 911, 2),
        link(base + "last-b.h", contents["last"], 911, 2),
        link(base + "out-a.h", b"", 912, 3),
        link(base + "out-b.h", b"", 912, 3),
        link(other + "out-doc.h", contents["out"], 912, 3),
        link(other + "out2-doc.h", contents["out2"], 913, 2),
        link(base + "out2-a.h", b"", 913, 2),
        link(base + "empty-a.h", b"", 914, 2),
        link(base + "empty-b.h", b"", 914, 2)]
    every = [
        link(base + "first-a.h", contents["first"], 910, 2),
        link(base + "first-b.h", contents["first"], 910, 2),
        link(base + "last-a.h", contents["last"], 911, 2),
        link(base + "last-b.h", contents["last"], 911, 2),
        link(base + "out-a.h", contents["out"], 912, 3),
        link(base + "out-b.h", contents["out"], 912, 3),
        link(other + "out-doc.h", contents["out"], 912, 3),
        link(other + "out2-doc.h", contents["out2"], 913, 2),
        link(base + "out2-a.h", contents["out2"], 913, 2),
        link(base + "empty-a.h", b"", 914, 2),
        link(base + "empty-b.h", b"", 914, 2)]
    m.add("oldxcode-links", "dmg",
          volume(names, t3, extras={"MacOSX10.3.9.pkg": mixed}, skip=skip),
          b"")
    xip.write_expectation(m, "oldxcode-links", t3)
    m.add("oldxcode-links-newc", "dmg",
          volume(names, t3, extras={"MacOSX10.3.9.pkg": every}, skip=skip,
                 fmt="newc"), b"")
    xip.write_expectation(m, "oldxcode-links-newc", t3)
    # Two links with data and one without: not known which data it gets.
    m.add("oldxcode-ambiguous", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              link(base + "amb-a.h", b"data", 920, 3),
              link(base + "amb-b.h", b"data", 920, 3),
              link(base + "amb-c.h", b"", 920, 3)]}), b"")

    # More SDK directories and aliases than the tool handles, and a directory
    # that is in the archive twice.
    m.add("oldxcode-dirs-flood", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("Developer/SDKs/MacOSX10.9.%d.sdk" % i, xip.DIR, 0o755, b"",
               "", 2000 + i, 2) for i in range(70)]}), b"")
    m.add("oldxcode-links-flood", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("Developer/SDKs/MacOSX10.3.%d.sdk" % i, xip.LINK, 0o755, b"",
               "MacOSX10.3.9.sdk", 3000 + i, 1) for i in range(1100)]}), b"")
    m.add("oldxcode-dir-twice", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("Developer/SDKs/MacOSX10.3.9.sdk", xip.DIR, 0o755, b"",
               "", 4000, 2)]}), b"")
    # A symbolic link with a target of 5000 bytes: an alias, and one inside
    # the SDK.
    m.add("oldxcode-link-long-alias", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("Developer/SDKs/MacOSX10.3.sdk", xip.LINK, 0o755, b"",
               "x" * 5000, 903, 1)]}), b"")
    m.add("oldxcode-link-long-inner", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("Developer/SDKs/MacOSX10.3.9.sdk/usr/lib/long", xip.LINK,
               0o755, b"", "x" * 5000, 904, 1)]}), b"")
    # Paths that leave the SDK, and an absolute path (not part of any SDK).
    m.add("oldxcode-dotdot", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("Developer/SDKs/MacOSX10.3.9.sdk/../../outside", xip.FILE, 0o644,
               b"outside", "", 901, 1)]}), b"")
    m.add("oldxcode-absolute", "dmg",
          volume(names, t, extras={"MacOSX10.3.9.pkg": [
              ("/Developer/SDKs/MacOSX10.3.9.sdk/usr/include/absolute.h",
               xip.FILE, 0o644, b"absolute", "", 902, 1)]}), b"")
    m.close()

