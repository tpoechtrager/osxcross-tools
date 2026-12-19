# Test data for .dmg input of the whole tool: disk images (UDIF with an Apple
# partition map and an HFS+ volume) with the made-up Xcodes of fixtures/xip.py
# in them, and old layouts with installer packages. What the tarballs must
# contain is the expectation of the .xip case of the same tree.
#
#   <name>.in                  the disk image
#   <name>.<tarball>.expect    the expected entries of a tarball (check-tar.py)
#   <name>.plan                the names of the tarballs of "-p all"
#   <name>.pkgs                for an image with installer packages: the
#                              files that are copied, "name<TAB>sha256"

import binascii
import hashlib
import os
import struct

from . import common, hfsplus, partitions, udif, xip


def volume_of(tree, name="Xcode"):
    """The HFS+ volume with the files of the tree. The files of a group are
    hard links to one inode."""
    b = hfsplus.Builder()
    b.volume_name = name
    inode = 100
    group_inode = {}
    for path in sorted(tree.entries):
        e = tree.entries[path]
        if e.kind == xip.DIR:
            b.add(path, "dir", mode=e.mode, mtime=e.mtime)
        elif e.kind == xip.LINK:
            b.add(path, "symlink", target=e.link, mode=e.mode,
                  mtime=e.mtime)
        elif e.group is None:
            b.add(path, "file", content=e.data, mode=e.mode, mtime=e.mtime)
        elif e.group not in group_inode:
            inode += 1
            group_inode[e.group] = inode
            b.add(path, "file", content=e.data, mode=e.mode, mtime=e.mtime,
                  is_inode=inode)
        else:
            b.add(path, "file", inode=group_inode[e.group], mode=e.mode,
                  mtime=e.mtime)
    return b.build()


def image_of(volume):
    """A UDIF image: driver descriptor, partition map (Apple_HFS from block
    64) and the volume in zlib blocks of 128 KiB, with a zero block and a
    free area at the end."""
    sectors = len(volume) // 512
    head, _ = partitions.apm(512, [("disk image", "Apple_HFS", 64, sectors)])
    disk = bytearray(head[:64 * 512]) + volume + bytes(8 * 512)
    plan = []
    left = sectors
    while left > 0:
        n = min(256, left)
        block = volume[(sectors - left) * 512:(sectors - left + n) * 512]
        plan.append(("zero" if not any(block) else "zlib", n))
        left -= n
    tables = [("Driver Descriptor Map (DDM : 0)", -1, 0, [("raw", 1)]),
              ("Apple (Apple_partition_map : 1)", 0, 1, [("raw", 63)]),
              ("disk image (Apple_HFS : 2)", 1, 64, plan),
              (" (Apple_Free : 3)", 2, 64 + sectors, [("ignore", 8)])]
    return udif.build(bytes(disk), tables)


def macbinary(data, resource=b""):
    """The data (and a resource fork) as a MacBinary III file: a header of
    128 bytes (name "Xcode.dmg", the CRC-16 of the first 124 bytes), each
    fork padded to a multiple of 128 bytes."""
    h = bytearray(128)
    h[1] = 9
    h[2:11] = b"Xcode.dmg"
    h[65:69] = b"devD"
    h[69:73] = b"dvdr"
    h[83:87] = struct.pack(">I", len(data))
    h[87:91] = struct.pack(">I", len(resource))
    h[102:106] = b"mBIN"
    h[122] = 130
    h[123] = 129
    h[124:126] = struct.pack(">H", binascii.crc_hqx(bytes(h[:124]), 0))

    def padded(fork):
        return fork + bytes(-len(fork) % 128)

    return bytes(h) + padded(data) + padded(resource)


def write(directory):
    m = common.Manifest(directory)

    for case, tree, order, chunk, checksum, expect, seed in xip.cases():
        # The trees of the .xip files; the order of the stream does not
        # matter here.
        if case not in ("tree", "beta-only", "beta-and-release", "names",
                        "toolchain-lib", "toolchain-both", "toolchain-none",
                        "no-macos", "big"):
            continue
        m.add("dmg-" + case, "dmg", image_of(volume_of(tree)), b"")
        xip.write_expectation(m, "dmg-" + case, tree)

    # The same image as a MacBinary file (the download of an old image) with
    # a resource fork, and one whose header is damaged.
    tree = [t for c, t, *_ in xip.cases() if c == "tree"][0]
    image = image_of(volume_of(tree))
    m.add("dmg-macbinary", "dmg", macbinary(image, b"resource" * 100), b"")
    damaged = bytearray(macbinary(image))
    damaged[10] ^= 1
    m.add("dmg-macbinary-damaged", "dmg", bytes(damaged), b"")

    # Too many SDK directories.
    m.add("dmg-sdk-flood", "dmg", image_of(volume_of(xip.flood())), b"")
    m.add("dmg-path-dotdot", "dmg", image_of(volume_of(xip.unsafe())), b"")

    # An old image: the SDKs of macOS are installer packages in Packages.
    packages = {
        "Packages/MacOSX10.4.Universal.pkg": common.random_bytes("p4", 90000),
        "Packages/MacOSX10.6.pkg": common.random_bytes("p6", 300000),
        "Packages/MacOSX10.5.pkg": common.random_bytes("p5", 4096),
    }
    other = {
        "Packages/MacOSXSupportPlugin.pkg": b"not an SDK",
        "Packages/MacOSX10.6.Patch.pkg": b"a patch",
        "Packages/iPhoneSDK4_3.pkg": b"for iOS",
        "About Xcode Tools.pdf": b"%PDF",
    }
    b = hfsplus.Builder()
    b.volume_name = "Xcode and iOS SDK"
    b.add("Packages", "dir")
    for path, data in list(packages.items()) + list(other.items()):
        b.add(path, "file", content=data)
    # A package of an old Xcode is a directory: it is not an SDK.
    b.add("Packages/MacOSX10.3.9.pkg", "dir")
    b.add("Packages/MacOSX10.3.9.pkg/Contents", "dir")
    m.add("dmg-packages", "dmg", image_of(b.build()), b"")
    with open(os.path.join(directory, "dmg-packages.pkgs"), "w") as f:
        for path in sorted(packages):
            f.write("%s\t%s\n" % (path.split("/")[1],
                                  hashlib.sha256(packages[path]).hexdigest()))

    # No application and no package.
    b = hfsplus.Builder()
    b.add("Applications", "dir")
    b.add("Applications/Other.app", "dir")
    b.add("Packages", "dir")
    b.add("Packages/Tools.pkg", "file", content=b"x")
    m.add("dmg-nothing", "dmg", image_of(b.build()), b"")
    m.close()
