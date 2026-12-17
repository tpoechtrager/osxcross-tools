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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_COMPRESS_XZ_H
#define XC_SDK_GEN_COMPRESS_XZ_H

// The xz container (LZMA2) on top of liblzma, which only this file uses (see
// third_party/xz/README.md). Decoding works on buffers, so that many
// threads can decode chunks at the same time; encoding is a stream that
// writes to a Sink.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "compress/sink.h"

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

// The same into a vector, for data of an unknown size; fails if the result
// would be larger than 'maxSize'.
bool decodeXz(const uint8_t *in, size_t inSize, std::vector<uint8_t> &out,
              size_t maxSize, std::string &error,
              uint64_t memoryLimit = DefaultXzMemoryLimit);

struct XzEncoderOptions {
  XzEncoderOptions() : level(5), threads(1), blockSize(0) {}

  int level;          // 0 to 9, as "xz -<level>"
  unsigned threads;   // worker threads; at least 1
  // The size of the blocks that are compressed independently, in bytes
  // of input. 0 chooses the one that liblzma derives from the level. The
  // output depends on the level and the block size, never on 'threads'.
  uint64_t blockSize;
};

// The size of the blocks of a stream at 'level', in bytes of input: three
// times the dictionary of the level, as "xz -T" chooses it, but at most
// 64 MiB. It depends on the level only, so the output does not depend on the
// liblzma version or the number of threads. An encoder holds one block of
// input and its state (about 40 MiB at level 5), and a block of output
// that is as large as the input only if the data cannot be compressed.
uint64_t xzBlockSize(int level);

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
bool encodeXzBlock(int level, const uint8_t *data, size_t size,
                   XzBlock &block, std::string &error);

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

// Writes one xz stream (LZMA2, CRC64) with the multithreaded encoder of
// liblzma. The encoder is used even for one thread, so that the bytes do not
// depend on the number of threads. Each worker holds the memory of one
// encoder (about 100 MB at level 5), plus a block of input.
class XzEncoder {
public:
  XzEncoder();
  ~XzEncoder();

  XzEncoder(const XzEncoder &) = delete;
  XzEncoder &operator=(const XzEncoder &) = delete;

  // Starts the stream; 'sink' must stay valid until finish() or the
  // destructor.
  bool begin(const XzEncoderOptions &options, Sink &sink,
             std::string &error);

  // Compresses 'size' bytes of input. Blocks while the workers are busy.
  bool write(const uint8_t *data, size_t size, std::string &error);

  // Writes the rest of the stream. The encoder cannot be used afterwards.
  bool finish(std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace compress

#endif // XC_SDK_GEN_COMPRESS_XZ_H
