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

// gzip on top of libdeflate, which only gzip.cpp and gzip-reference.cpp
// include (see third_party/libdeflate/README.md).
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

// A raw deflate stream (RFC 1951), written as a stream with a memory that
// does not depend on the size of the data. The data is compressed in blocks
// of GzipBlockSize, so that no match reaches into the block before. Level 0
// stores the data. The CRC-32 and the sizes are for ZIP entries.
class DeflateStream : public Sink {
public:
  DeflateStream(int level, Sink &output);
  ~DeflateStream() override;
  DeflateStream(const DeflateStream &) = delete;
  DeflateStream &operator=(const DeflateStream &) = delete;

  bool write(const uint8_t *data, size_t size) override;

  // Writes the last block. Fails, with a reason, also if a write() failed.
  bool finish(std::string &error);

  // Of the data that was written, complete after finish().
  uint32_t getCrc() const { return crc; }
  uint64_t getSize() const { return total; }
  uint64_t getCompressedSize() const { return compressed; }

private:
  bool compressBlock(bool last);

  Sink &output;
  void *compressor; // libdeflate_compressor
  std::vector<uint8_t> input;
  uint32_t crc;
  uint64_t total;
  uint64_t compressed;
  std::string failure;
};

// One gzip member, written as a stream with a memory that does not depend on
// the size of the data, for readers that read only one member (Apple's
// installer). The data is compressed in blocks of GzipBlockSize, whose
// deflate blocks are joined, so that no match reaches into the block before.
// The header is that of Apple's payloads: no name, no time, the OS byte 3.
class GzipStream : public Sink {
public:
  GzipStream(int level, Sink &output);
  GzipStream(const GzipStream &) = delete;
  GzipStream &operator=(const GzipStream &) = delete;

  bool write(const uint8_t *data, size_t size) override;

  // Writes the last block and the trailer. Fails, with a reason, also if a
  // write() failed.
  bool finish(std::string &error);

private:
  // Writes the header before the first bytes of the deflate stream.
  class Framing : public Sink {
  public:
    explicit Framing(Sink &output) : output(output), started(false) {}
    bool write(const uint8_t *data, size_t size) override;

    Sink &output;
    bool started;
  };

  Framing framing;
  DeflateStream deflate;
};

// Where decodeGzipStream() gets the compressed bytes from.
typedef StreamInput GzipInput;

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

// Like decodeGzipStream() for one raw deflate stream (RFC 1951), such as the
// data of a ZIP entry. The input must end where the stream ends; nothing is
// checked but the form of the stream.
bool decodeDeflateStream(StreamInput &input, Sink &output, std::string &error);

// Like decodeGzipStream(), but the input must be exactly one member: another
// one and any other bytes after it are an error.
bool decodeGzipMember(GzipInput &input, Sink &output, std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H
