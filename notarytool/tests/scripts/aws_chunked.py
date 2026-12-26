#!/usr/bin/env python3
#
# The body of an upload to S3 in the form "aws-chunked" with a checksum in a
# trailer (x-amz-content-sha256: STREAMING-UNSIGNED-PAYLOAD-TRAILER), which
# the SDKs of Amazon send and notarytool does not. notary-server.py takes it
# with --other-client.
#
# Usage: aws_chunked.py <body> <decoded length>
#          Writes the decoded data of the file <body> to the standard output.
#          Exits with 1 and a message if the body is not right.
#
# Only the checksum CRC32 is known.

import base64
import io
import sys
import zlib


def readLine(read):
    line = b""

    while not line.endswith(b"\r\n"):
        byte = read(1)
        if not byte or len(line) > 4096:
            raise ValueError("a line without an end")
        line += byte

    return line[:-2]


def readExactly(read, size):
    data = b""

    while len(data) < size:
        part = read(size - len(data))
        if not part:
            raise ValueError("the body ends early")
        data += part

    return data


def decode(read, length):
    """The data, the sizes of the chunks and the names of the trailers of a
    body that read(n) gives, of which 'length' bytes of data are expected."""
    parts, sizes, total = [], [], 0

    while True:
        size = int(readLine(read).split(b";")[0], 16)
        sizes.append(size)
        if not size:
            break
        total += size
        if size < 0 or total > length:
            raise ValueError("more data than announced")
        parts.append(readExactly(read, size))
        if readExactly(read, 2) != b"\r\n":
            raise ValueError("a chunk without its end")

    data = b"".join(parts)
    if total != length:
        raise ValueError("%d bytes instead of %d" % (total, length))

    trailers = {}
    while True:
        line = readLine(read)
        if not line:
            break
        name, _, value = line.decode("latin-1").partition(":")
        trailers[name.lower()] = value.strip()

    checksum = base64.b64encode(zlib.crc32(data).to_bytes(4, "big")).decode()
    if list(trailers) != ["x-amz-checksum-crc32"]:
        raise ValueError("no CRC32 as the only trailer: %s" % list(trailers))
    if trailers["x-amz-checksum-crc32"] != checksum:
        raise ValueError("wrong CRC32")

    return data, sizes, list(trailers)


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: aws_chunked.py <body> <decoded length>")

    with open(sys.argv[1], "rb") as f:
        body = io.BytesIO(f.read())

    try:
        data = decode(body.read, int(sys.argv[2]))[0]
        if body.read(1):
            raise ValueError("data after the body")
    except ValueError as failure:
        sys.exit(str(failure))

    sys.stdout.buffer.write(data)


if __name__ == "__main__":
    main()
