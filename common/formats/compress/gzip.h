/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H

// gzip on top of libdeflate, which only gzip.cpp uses (see
// third_party/libdeflate/README.md).
//
// Output: a stream is cut into blocks that are compressed on their own into
// complete gzip members, so that many threads can encode the blocks of one or
// several streams at the same time. The members one after the other are a
// valid gzip file (RFC 1952, section 2.2), which gzip, Python and tar read as
// one stream.
//
// Input: libdeflate decodes only whole buffers, so decodeGzipStream() has its
// own inflate for streams of any size (a 3 GB payload of an installer).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/compress/sink.h"

namespace compress {

const int GzipMinLevel = 1;
const int GzipMaxLevel = 12;
const int GzipDefaultLevel = 6;

// The size of the blocks of input of a stream: 4 MiB, which at level 6 is
// 0.15% larger than 16 MiB on the macOS SDK of Xcode 27.3 and 0.7% smaller
// than 1 MiB.
const size_t GzipBlockSize = 4u << 20;

// The memory that the state of one encoder needs at 'level', in bytes
// (without the input and the output); 0 for an invalid level. Measured with
// libdeflate 1.27: 0.2 MiB at level 1, 0.7 at 2 to 4, 0.9 at 5 to 9 and 8.6
// at 10 to 12.
uint64_t gzipEncoderMemory(int level);

// Compresses 'size' bytes (0 is allowed) into one gzip member in 'member'.
// The header has no name and no time, and the OS byte is 255 (unknown), so
// the bytes depend only on 'data' and 'level' (1 to 12; XFL is 4 for
// level 1, 2 for levels 8 and above and 0 between, as libdeflate writes it)
// and not on the machine, the thread or the libdeflate CPU features. Blocks are
// independent, so any number of threads can call this at the same time.
bool encodeGzipBlock(int level, const uint8_t *data, size_t size,
                     std::vector<uint8_t> &member, std::string &error);

// Where decodeGzipStream() gets the compressed bytes from.
class GzipInput {
public:
  virtual ~GzipInput() {}

  // Stores the next bytes of the stream in 'buffer' (at most 'capacity') and
  // their number in 'count', which is 0 only at the end of the input. Fails
  // with a reason if the input cannot be read.
  virtual bool read(uint8_t *buffer, size_t capacity, size_t &count,
                    std::string &error) = 0;
};

// Decodes a gzip stream of any size in pieces, with a window of 32 KiB and
// buffers of 64 KiB, so that its memory does not depend on the size of the
// data (libdeflate decodes only whole buffers). The stream is one or more
// members one after the other (RFC 1952, section 2.2); the CRC-32 and the
// size of each member are checked. The output goes to 'output' in pieces of at
// most 64 KiB, which is also where an error shows up: data that was written
// before the error is not taken back. Bytes after the last member that do
// not start another one are ignored, as gzip does (with a warning). Fails
// with a lower case reason without a period for a header or data that is
// wrong or cut off, a wrong checksum (of a member and of a header that has
// one), and for an input or output that fails, also after the last member.
//
// The Huffman codes are checked as zlib does: oversubscribed or incomplete
// codes are errors, except one code of one bit for the literals and
// lengths or the distances, and no distance code at all if no match is
// coded. Like zlib, it refuses a dynamic block that declares 31 or 32
// distance codes (RFC 1951 allows them if the last two are unused), which no
// encoder writes.
bool decodeGzipStream(GzipInput &input, Sink &output, std::string &error);

enum GzipReferenceResult {
  GZIP_REFERENCE_OK,
  GZIP_REFERENCE_TOO_LARGE, // the output would be more than the limit
  GZIP_REFERENCE_FAILED     // 'error' says why (libdeflate only says "bad")
};

// A second decoder for the tests and fuzz targets, which compare it with
// decodeGzipStream(): libdeflate decodes one whole member into a buffer. Takes
// the members at the start of in[0, inSize) one after the other, as
// decodeGzipStream() does (at least one; another only if the next two bytes
// are the gzip magic number; other bytes after the last are ignored), and
// puts the output of all of them in 'out'. It accepts more than
// decodeGzipStream() (it does not check the header CRC, and allows
// reserved codes that a Huffman tree can assign), so only streams that both
// decode have to give the same bytes. An output of more than 'limit' bytes in
// total is GZIP_REFERENCE_TOO_LARGE.
GzipReferenceResult decodeGzipReference(const uint8_t *in, size_t inSize,
                                        size_t limit,
                                        std::vector<uint8_t> &out,
                                        std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H
