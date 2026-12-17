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
