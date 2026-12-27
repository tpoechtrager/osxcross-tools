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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_XZ_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_XZ_H

// The xz container (LZMA2) on top of liblzma, which only this file uses (see
// third_party/xz/README.md). Decoding works on buffers, so that many
// threads can decode chunks at the same time. Encoding works on blocks that
// are compressed independently, so that many threads can encode the blocks of
// one or several streams at the same time.

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/compress/sink.h"

namespace compress {

// The largest amount of memory that decodeXz() lets a stream ask for (the
// dictionary size is in the header of the stream, so hostile input could
// ask for gigabytes).
const uint64_t DefaultXzMemoryLimit = 512ull << 20;

// Decodes the xz streams in [in, in + inSize) into 'out'. Streams may be
// concatenated and padded with zero bytes as the format allows, anything
// else after the last one is an error. The check of the stream (CRC32,
// CRC64, SHA-256) is verified, if there is one.
//
// 'out' must be able to hold the decoded data; 'outSize' is how much of it
// was used. Fails with a message if the data is corrupt or truncated, if it
// does not fit into 'outCapacity' ("output too large") or if a stream needs
// more than 'memoryLimit' bytes of memory.
bool decodeXz(const uint8_t *in, size_t inSize, uint8_t *out,
              size_t outCapacity, size_t &outSize, std::string &error,
              uint64_t memoryLimit = DefaultXzMemoryLimit);

// Decode a prefix until the input or output buffer runs out. 'written'
// receives the number of decoded bytes. The input may itself be a prefix.
// This does not check the integrity or completeness of the stream.
bool decodeXzPrefix(const uint8_t *in, size_t inSize, uint8_t *out,
                    size_t capacity, size_t &written, std::string &error);

// Decode into a vector for data of an unknown size. Fail if the result
// would be larger than 'maxSize'.
bool decodeXz(const uint8_t *in, size_t inSize, std::vector<uint8_t> &out,
              size_t maxSize, std::string &error,
              uint64_t memoryLimit = DefaultXzMemoryLimit);

// Decodes xz streams of any size in pieces: buffers of 64 KiB, and the
// memory of the dictionary that the stream declares (at most 'memoryLimit').
// The streams may be concatenated and padded with zero bytes as the format
// allows; anything else after the last one is an error. The check of the
// stream is verified. With 'allowLzma' the input may also be a .lzma file
// (LZMA_alone, as the XAR style application/x-lzma can be). The output goes
// to 'output' in pieces of at most 64 KiB, which is also where an error shows
// up: data that was written before the error is not taken back. Fails with a
// lower case reason without a period for data that is wrong or cut off, and
// for an input or output that fails.
bool decodeXzStream(StreamInput &input, Sink &output, std::string &error,
                    bool allowLzma = false,
                    uint64_t memoryLimit = DefaultXzMemoryLimit);

// Compresses 'size' bytes (at least 1) into one xz stream of one block, for
// data of a few megabytes at most, such as the chunks of disk images. 'out'
// is replaced.
bool encodeXz(int level, const uint8_t *data, size_t size,
              std::vector<uint8_t> &out, std::string &error);

// The size of the blocks of a stream at 'level', in bytes of input: three
// times the dictionary of the level, as "xz -T" chooses it, but at most
// 64 MiB. It depends on the level only, so the output does not depend on the
// liblzma version or the number of threads. An encoder holds one block of
// input and its state (about 40 MiB at level 5), and a block of output
// that is as large as the input only if the data cannot be compressed.
uint64_t xzBlockSize(int level);

// The memory that the state of one encoder needs at 'level', in bytes
// (without the input and the output); 0 for an invalid level. About 94 MB at
// level 5.
uint64_t xzEncoderMemory(int level);

// One block of an xz stream (LZMA2, CRC64), encoded on its own.
struct XzBlock {
  XzBlock() : unpaddedSize(0), uncompressedSize(0) {}

  std::vector<uint8_t> data; // block header, data, padding and check
  uint64_t unpaddedSize;     // for the index of the stream
  uint64_t uncompressedSize;
};

// Compresses 'size' bytes (at least 1) into a block. Blocks are independent,
// so any number of threads can call this at the same time, and the stream
// is the same whichever thread encodes which block.
//
// If 'consumed' is not null, the bytes of the input that the encoder has
// taken are added to it while it works (in steps of 'step' bytes), so that
// another thread can show the progress; they all are added when the call
// returns. The bytes of the block do not depend on 'consumed' and 'step'.
bool encodeXzBlock(int level, const uint8_t *data, size_t size,
                   XzBlock &block, std::string &error,
                   std::atomic<uint64_t> *consumed = nullptr,
                   size_t step = 1u << 20);

// Puts blocks together to a stream: header(), the blocks in order, trailer().
// A stream without blocks is valid. 'level' of the encoder does not matter
// to the stream, the decoder reads the filter from each block.
class XzStream {
public:
  XzStream();
  ~XzStream();

  XzStream(const XzStream &) = delete;
  XzStream &operator=(const XzStream &) = delete;

  // The 12 bytes that start the stream (empty if the encoder failed, which
  // cannot happen with these flags).
  void header(std::vector<uint8_t> &out) const;

  // Records a block, which the caller writes after the previous one.
  bool add(const XzBlock &block, std::string &error);

  // The index and the footer, which end the stream.
  bool trailer(std::vector<uint8_t> &out, std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_XZ_H
