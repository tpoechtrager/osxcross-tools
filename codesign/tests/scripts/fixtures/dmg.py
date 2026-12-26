# Writes synthetic disk images in Apple's UDIF format for the tests,
# independently of the C++ code of codesign: data, an XML property list and
# the 512-byte "koly" trailer (version 4) at the end that points to both.
# The fields follow UDIFResourceFile as hdiutil writes it. codesign only
# reads the trailer, so the data is a pattern and not a file system.

import struct

TRAILER_SIZE = 512
PLIST = b'<?xml version="1.0"?><plist version="1.0"><dict/></plist>\n'


def build(size, signature_offset=0):
    """An image with 'size' bytes of data. signature_offset is written into
    the trailer at byte 296, where a signed image has the offset of its
    signature."""
    data = bytes((3 + 7 * i) % 256 for i in range(size))
    trailer = bytearray(TRAILER_SIZE)
    # signature, version, header size, flags (flattened)
    struct.pack_into(">4sIII", trailer, 0, b"koly", 4, TRAILER_SIZE, 1)
    # data fork offset and length
    struct.pack_into(">QQ", trailer, 24, 0, size)
    # XML offset and length
    struct.pack_into(">QQ", trailer, 216, size, len(PLIST))
    struct.pack_into(">Q", trailer, 296, signature_offset)
    # image variant (device image)
    struct.pack_into(">I", trailer, 488, 1)
    return data + PLIST + bytes(trailer)


ENCRYPTED_HEADER_SIZE = 72


def build_encrypted(size, header_size=4096, blobs=((1, 40),)):
    """An image as hdiutil encrypts one (version 2): the header of 72
    bytes, the authentication table, one blob per (mechanism, length) of
    'blobs' behind it, zeros up to 'header_size' and 'size' bytes of
    "encrypted" data. codesign reads neither the blobs nor the data, so
    both are patterns."""
    header = struct.pack(
        ">8sIIIIIII16sIQQ", b"encrcdsa", 2, 16, 5, 0x80000001, 256, 91,
        160, bytes(range(16)), 512, size, header_size)
    table = struct.pack(">I", len(blobs))
    offset = ENCRYPTED_HEADER_SIZE + 4 + 20 * len(blobs)
    contents = b""
    for mechanism, length in blobs:
        table += struct.pack(">IQQ", mechanism, offset, length)
        contents += bytes((mechanism * 64 + i) % 256 for i in range(length))
        offset += length
    area = header + table + contents
    assert len(area) <= header_size
    data = bytes((5 + 11 * i) % 256 for i in range(size))
    return area + bytes(header_size - len(area)) + data
