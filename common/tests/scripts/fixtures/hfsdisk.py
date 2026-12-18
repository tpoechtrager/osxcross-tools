# Test data for image/hfs-disk: disks with an Apple partition map in which the
# HFSX volume of fixtures/hfsplus.py is the third partition, behind a
# partition that holds no volume, as a raw disk and as a UDIF image of it. The
# expected output is the bytes of the volume (the partition that the test
# expects). The cases without a volume (zeros in every partition) have no
# expected output, so that the test expects the "no volume" result.

import struct

from . import common, hfsplus, udif

BLOCK = 512
DRIVER = (8, 4)             # first block and number of blocks
HFS_FIRST = 64


def apm_disk(volume, with_volume):
    """The disk: the map in the blocks 1 to 4, a partition of type
    Apple_Driver43 (zeros), the volume as Apple_HFS (or zeros in its place)."""
    count = len(volume) // BLOCK
    parts = [("Apple", "Apple_partition_map", 1, 4),
             ("Driver", "Apple_Driver43", DRIVER[0], DRIVER[1]),
             ("Macintosh", "Apple_HFS", HFS_FIRST, count)]
    disk = bytearray((HFS_FIRST + count + 8) * BLOCK)
    struct.pack_into(">2sHIH", disk, 0, b"ER", BLOCK, len(disk) // BLOCK, 0)
    for i, (name, ptype, start, blocks) in enumerate(parts):
        struct.pack_into(">2sHIII32s32s", disk, (i + 1) * BLOCK, b"PM", 0,
                         len(parts), start, blocks, name.encode(),
                         ptype.encode())
    if with_volume:
        disk[HFS_FIRST * BLOCK:(HFS_FIRST + count) * BLOCK] = volume
    return bytes(disk)


def write(directory):
    m = common.Manifest(directory)
    volume = hfsplus.hfsx_model().build()
    assert len(volume) % BLOCK == 0

    for suffix, with_volume in (("", True), ("-no-volume", False)):
        disk = apm_disk(volume, with_volume)
        expected = volume if with_volume else None
        m.add("apm" + suffix, "hfsdisk", disk, expected)
        image = udif.build(disk, [("Disk (Apple_HFS : 0)", 0, 0,
                                   [("zlib", len(disk) // BLOCK)])])
        m.add("udif" + suffix, "hfsdisk", image, expected)
    m.close()
