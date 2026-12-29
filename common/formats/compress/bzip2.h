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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_BZIP2_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_BZIP2_H

// bzip2 data on top of libbz2, which only bzip2.cpp includes (see
// third_party/bzip2/README.md): decoding the blocks of UDIF images, the members
// of XAR archives and standalone bzip2 files, and encoding the blocks of UDIF
// images.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/compress/sink.h"

namespace compress {

// Decodes the bzip2 streams in in[0, inSize) (one, or several one after the
// other) into out[0, outCapacity); 'outSize' is the number of bytes written.
// Bytes after the last stream that do not start another one are ignored, as
// the bzip2 tool does. Fails with a lower case reason without a period for
// data that is wrong or cut off, and if the output does not fit ("output too
// large"; 'outSize' is then the capacity). Both buffer lengths must fit in
// unsigned int. Larger lengths fail before any bytes are read or written.
bool decodeBzip2(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error);

// Encodes in[0, inSize) as one bzip2 stream into 'out', with blocks of
// 'blockSize' times 100000 bytes (1 to 9). The same input gives the same
// output. 'inSize' must fit in unsigned int, with room for the result.
bool encodeBzip2(int blockSize, const uint8_t *in, size_t inSize,
                 std::vector<uint8_t> &out, std::string &error);

// The same for a stream of any size, in pieces: the memory does not depend
// on the size of the data (libbz2 needs up to 3.7 MB of tables for the block
// size of the stream). The output goes to 'output' in pieces of at most
// 64 KiB, which is also where an error shows up: data that was written
// before the error is not taken back. Bytes after the last stream that do
// not start another one are ignored. Fails for data that is wrong or cut off
// and for an input or output that fails.
bool decodeBzip2Stream(StreamInput &input, Sink &output, std::string &error);

// One bzip2 stream, written as a stream with a memory that does not depend on
// the size of the data.
class Bzip2Stream : public Sink {
public:
  // 'blockSize' as for encodeBzip2().
  Bzip2Stream(int blockSize, Sink &output);
  ~Bzip2Stream() override;
  Bzip2Stream(const Bzip2Stream &) = delete;
  Bzip2Stream &operator=(const Bzip2Stream &) = delete;

  bool write(const uint8_t *data, size_t size) override;

  // Writes the end of the stream. Fails, with a reason, also if a write()
  // failed.
  bool finish(std::string &error);

private:
  bool run(const uint8_t *data, size_t size, bool last);

  Sink &output;
  void *stream; // bz_stream, null if not started
  std::vector<uint8_t> buffer;
  std::string failure;
};

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_BZIP2_H
