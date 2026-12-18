# Test data for image/partitions: disks with a GUID partition table and an MBR
# that sfdisk writes (and lists, as the reference), Apple partition maps that
# a small writer makes, and disks without a table. Each case is a disk of
# 4 MiB; the expected output is one line per partition:
# scheme, type, name, offset and size (bytes), separated by tabs.

import json
import os
import shutil
import struct
import subprocess
import tempfile

from . import common

DISK = 4 << 20


def line(scheme, ptype, name, offset, size):
    return "%s\t%s\t%s\t%d\t%d\n" % (scheme, ptype, name, offset, size)


def sfdisk(label, script):
    """A disk image that sfdisk partitioned, and its listing."""
    tool = shutil.which("sfdisk")
    if not tool:
        return None, None
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "disk")
        with open(path, "wb") as f:
            f.truncate(DISK)
        p = subprocess.run([tool, "-q", path], input=script.encode(),
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if p.returncode != 0:
            raise RuntimeError("sfdisk: " + p.stderr.decode())
        listing = subprocess.run([tool, "--json", path],
                                 stdout=subprocess.PIPE, check=True)
        with open(path, "rb") as f:
            disk = f.read()
    table = json.loads(listing.stdout)["partitiontable"]
    out = ""
    for part in table["partitions"]:
        if label == "gpt":
            out += line("gpt", part["type"].lower(), part.get("name", ""),
                        part["start"] * 512, part["size"] * 512)
        else:
            out += line("mbr", "0x%02x" % int(part["type"], 16), "",
                        part["start"] * 512, part["size"] * 512)
    return disk, out


def apm(block_size, parts, with_driver=True):
    """parts: (name, type, first block, blocks), the blocks in units of
    block_size. The map itself is the first entry."""
    disk = bytearray(DISK)
    if with_driver:
        struct.pack_into(">2sHIH", disk, 0, b"ER", block_size,
                         DISK // block_size, 0)
    entries = [("Apple", "Apple_partition_map", 1, len(parts) + 1)] + parts
    for i, (name, ptype, start, count) in enumerate(entries):
        o = (i + 1) * block_size
        struct.pack_into(">2sHIII32s32s", disk, o, b"PM", 0, len(entries),
                         start, count, name.encode(), ptype.encode())
    expected = ""
    for name, ptype, start, count in entries:
        expected += line("apm", ptype, name, start * block_size,
                         count * block_size)
    return bytes(disk), expected


def write(directory):
    m = common.Manifest(directory)

    disk, out = sfdisk("gpt", "label: gpt\n"
                       "start=64, size=2048, "
                       "type=48465300-0000-11AA-AA11-00306543ECAC, "
                       "name=\"Mac HFS+\"\n"
                       "start=4096, size=1024, "
                       "type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B, "
                       "name=\"EFI System\"\n"
                       "start=6144, size=512, "
                       "type=0FC63DAF-8483-4772-8E79-3D69D8477DE4, "
                       "name=\"äö 日\"\n")
    if disk is not None:
        m.add("gpt", "partitions", disk, out.encode())

    disk, out = sfdisk("dos", "label: dos\n"
                       "start=64, size=2048, type=af\n"
                       "start=4096, size=1024, type=0c\n"
                       "start=6144, size=1024, type=83\n")
    if disk is not None:
        m.add("mbr", "partitions", disk, out.encode())

    for name, size in (("apm-512", 512), ("apm-2048", 2048)):
        disk, out = apm(size, [("disk image", "Apple_HFS", 16, 100),
                               ("Macintosh", "Apple_Driver_ATAPI", 8, 4),
                               ("", "Apple_Free", 200, 20)])
        m.add(name, "partitions", disk, out.encode())

    disk, out = apm(512, [("disk image", "Apple_HFS", 64, 100)],
                    with_driver=False)
    m.add("apm-without-driver-map", "partitions", disk, out.encode())

    # An entry that reaches beyond the disk is left out.
    disk, out = apm(512, [("ok", "Apple_HFS", 64, 100),
                          ("bad", "Apple_HFS", 64, 1 << 30)])
    out = out.replace(line("apm", "Apple_HFS", "bad", 64 * 512,
                           (1 << 30) * 512), "")
    m.add("apm-entry-outside", "partitions", disk, out.encode())

    whole = common.random_bytes("part-none", 4096) + bytes(DISK - 4096)
    m.add("none", "partitions", whole,
          line("none", "", "", 0, DISK).encode())
    m.add("empty-disk", "partitions", b"", line("none", "", "", 0, 0).encode())

    # A damaged table is not an error; the disk is then one partition.
    bad = bytearray(DISK)
    bad[0:2] = b"ER"
    bad[512:514] = b"XX"
    m.add("apm-damaged", "partitions", bytes(bad),
          line("none", "", "", 0, DISK).encode())
    bad = bytearray(DISK)
    bad[512:520] = b"EFI PART"
    struct.pack_into("<QII", bad, 512 + 72, 1 << 40, 1 << 30, 128)
    m.add("gpt-damaged", "partitions", bytes(bad),
          line("none", "", "", 0, DISK).encode())
    m.close()
