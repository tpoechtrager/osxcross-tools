#!/usr/bin/env python3
"""Decodes a UDIF image and checks its checksums and its GPT, independent of
the code of the tools.

    udif-check.py <image> [<raw disk>]

Prints "sectors=<n> variant=<n>" and per block table
"table <id> sector=<n> sectors=<n> types=<types> name=<name>". LZFSE blocks
cannot be decoded.
"""

import bz2
import lzma
import plistlib
import struct
import sys
import zlib

SECTOR = 512
TYPES = {0: "zero", 1: "raw", 2: "ignore", 0x80000005: "zlib",
         0x80000006: "bzip2", 0x80000008: "xz"}


def require(condition, message):
    if not condition:
        sys.exit("udif-check: " + message)


def decode_table(image, data, sectors_total, fork_length):
    magic, version, start, sectors, offset = struct.unpack(">4sIQQQ",
                                                           data[:32])
    require(magic == b"mish" and version == 1, "not a block table")
    require(offset == 0, "data offset of a table")
    kind, bits, checksum = struct.unpack(">III", data[64:76])
    require(kind == 2 and bits == 32, "checksum type of a table")
    count, = struct.unpack(">I", data[200:204])
    require(len(data) == 204 + 40 * count, "size of a table")
    disk = bytearray(sectors * SECTOR)
    crc = 0
    next_sector = 0
    types = []

    for i in range(count):
        kind, _, first, number, at, length = struct.unpack(
            ">IIQQQQ", data[204 + 40 * i:244 + 40 * i])

        if kind == 0xffffffff:
            require(i == count - 1 and first == sectors, "end block")
            break

        require(first == next_sector and number > 0, "blocks with gaps")
        require(at + length <= fork_length, "block outside the data fork")
        next_sector += number
        size = number * SECTOR
        stored = image[at:at + length]

        if kind in (0, 2):
            require(length == 0, "stored bytes of an empty block")
            decoded = bytes(size)
        else:
            require(number <= 2048, "block above 2048 sectors")

            if kind == 1:
                decoded = stored
            elif kind == 0x80000005:
                decoded = zlib.decompress(stored)
            elif kind == 0x80000006:
                decoded = bz2.decompress(stored)
            elif kind == 0x80000008:
                decoded = lzma.decompress(stored, lzma.FORMAT_XZ)
            else:
                sys.exit("udif-check: block type %#x" % kind)

            require(kind == 1 or length < size, "block did not get smaller")

        require(len(decoded) == size, "decoded size of a block")
        disk[first * SECTOR:next_sector * SECTOR] = decoded

        if kind != 2:
            crc = zlib.crc32(decoded, crc)

        if TYPES[kind] not in types:
            types.append(TYPES[kind])

    require(next_sector == sectors, "sectors that no block covers")
    require(crc == checksum, "checksum of a table")
    return start, disk, checksum, types


def check_header(disk, at, other, total):
    header = bytearray(disk[at * SECTOR:(at + 1) * SECTOR])
    require(header[:8] == b"EFI PART", "no GPT header")
    size, crc = struct.unpack("<II", header[12:20])
    header[16:20] = bytes(4)
    require(zlib.crc32(header[:size]) == crc, "CRC of a GPT header")
    mine, alternate, first, last = struct.unpack("<QQQQ", header[24:56])
    require(mine == at and alternate == other, "sectors of a GPT header")
    require(first == 34 and last == total - 34, "usable sectors")
    entries_at, = struct.unpack("<Q", header[72:80])
    count, entry_size, entries_crc = struct.unpack("<III", header[80:92])
    entries = disk[entries_at * SECTOR:entries_at * SECTOR +
                   count * entry_size]
    require(zlib.crc32(entries) == entries_crc, "CRC of the GPT entries")
    return bytes(header[56:72]), bytes(entries)


def check_gpt(disk):
    total = len(disk) // SECTOR
    require(disk[450] == 0xee and disk[510:512] == b"\x55\xaa",
            "no protective MBR")
    require(struct.unpack("<II", disk[454:462]) == (1, total - 1),
            "size of the protective MBR")
    require(check_header(disk, 1, total - 1, total) ==
            check_header(disk, total - 1, 1, total), "GPT copies differ")


def check_map(disk, starts):
    """An MBR or an Apple partition map: every partition is inside the disk
    and starts a table."""
    places = []

    if disk[SECTOR:SECTOR + 2] == b"PM":
        count = struct.unpack(">I", disk[SECTOR + 4:SECTOR + 8])[0]

        for i in range(1, count + 1):
            require(disk[i * SECTOR:i * SECTOR + 2] == b"PM", "map entry")
            places.append(struct.unpack(">II", disk[i * SECTOR + 8:
                                                    i * SECTOR + 16]))
    else:
        require(disk[510:512] == b"\x55\xaa", "no partition map")

        for i in range(4):
            entry = disk[446 + 16 * i:462 + 16 * i]

            if entry[4]:
                places.append(struct.unpack("<II", entry[8:16]))

    require(places, "no partitions")

    for first, count in places:
        require((first + count) * SECTOR <= len(disk), "partition outside")
        require(first in starts, "partition without a table of its own")


def main():
    with open(sys.argv[1], "rb") as file:
        image = file.read()

    trailer = image[-512:]
    require(trailer[:4] == b"koly", "no trailer")
    version, header_size, flags = struct.unpack(">III", trailer[4:16])
    require((version, header_size, flags) == (4, 512, 1), "trailer header")
    fork_offset, fork_length = struct.unpack(">QQ", trailer[24:40])
    require(fork_offset == 0, "offset of the data fork")
    require(struct.unpack(">I", trailer[80:84])[0] == 0,
            "data fork checksum")
    xml_offset, xml_length = struct.unpack(">QQ", trailer[216:232])
    require(xml_offset == fork_length and
            xml_offset + xml_length + 512 == len(image), "place of the plist")
    kind, bits, master = struct.unpack(">III", trailer[352:364])
    require(kind == 2 and bits == 32, "master checksum type")
    variant, total = struct.unpack(">IQ", trailer[488:500])

    plist = plistlib.loads(image[xml_offset:xml_offset + xml_length])
    disk = bytearray(total * SECTOR)
    checksums = b""
    end = 0
    starts = set()
    print("sectors=%d variant=%d" % (total, variant))

    for entry in plist["resource-fork"]["blkx"]:
        start, part, checksum, types = decode_table(image, entry["Data"],
                                                    total, fork_length)
        starts.add(start)
        require(start == end, "tables with gaps")
        end = start + len(part) // SECTOR
        disk[start * SECTOR:end * SECTOR] = part
        checksums += struct.pack(">I", checksum)
        print("table %s sector=%d sectors=%d types=%s name=%s" %
              (entry["ID"], start, len(part) // SECTOR, ",".join(types),
               entry["Name"]))

    require(end == total, "sectors that no table covers")
    require(zlib.crc32(checksums) == master, "master checksum")

    if variant == 1:
        if disk[SECTOR:SECTOR + 8] == b"EFI PART":
            check_gpt(disk)
        else:
            check_map(disk, starts)

    if len(sys.argv) > 2:
        with open(sys.argv[2], "wb") as file:
            file.write(disk)


main()
