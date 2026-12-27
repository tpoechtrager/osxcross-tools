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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_PBZX_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_PBZX_H

// Observed layout of Xcode .xip Content and compressed Apple Archive
// streams produced by aa on macOS 26. All integers are big-endian.
//
//   4 bytes magic, u64 nominal chunk size
//   until EOF: u64 decoded size, u64 stored size, stored bytes
//
// The field after the magic appears to be the nominal chunk size (16 MiB
// in the Xcode files examined). The reader skips it and uses each chunk's
// own sizes. Equal sizes mean raw bytes. Otherwise the magic identifies
// the codec for each independent chunk: pbzx (xz), pbzz (zlib), pbze
// (LZFSE with the library), pbz4 (LZ4) or pbzb (LZBITMAP). The last two
// can be listed but their compressed chunks cannot be decoded.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

struct PbzxChunk {
  PbzxChunk()
      : offset(0), storedSize(0), size(0), start(0), raw(false), kind('x') {}

  uint64_t offset;     // of the stored bytes in the source
  uint64_t storedSize; // the length of the stored bytes
  uint64_t size;       // the length after decoding
  uint64_t start;      // the position of the decoded bytes in the stream
  bool raw;            // the stored bytes are the data
  char kind;           // the last letter of the magic: x, e, z, 4 or b
};

// The largest chunk that is accepted (the .xip files have 16 MiB).
const uint64_t PbzxMaxChunkSize = 1u << 30;

// The most stored bytes of a chunk that decodes to 'size' bytes. Compressed
// data that does not get smaller is stored raw, so this is generous. It
// bounds the buffer for the stored bytes by the limit for 'size'.
inline uint64_t pbzxMaxStoredSize(uint64_t size) {
  return size + size / 8 + (64u << 10);
}

// Reads the header and the headers of all chunks, and nothing else. Fails
// if the magic is wrong, if a chunk header is cut off, if a chunk has no
// data or more than PbzxMaxChunkSize bytes, if it stores more than
// pbzxMaxStoredSize() or if its stored bytes are not inside the source. The
// source must end with the last chunk (a XAR file that is the Content: use a
// SliceSource).
bool listPbzxChunks(const Source &source, std::vector<PbzxChunk> &chunks,
                    std::string &error);

// Decodes one chunk. 'stored' holds chunk.storedSize bytes and 'out' has room
// for chunk.size bytes. Fails if the data is corrupt, or does not decode to
// exactly chunk.size bytes. It can be called by several threads at once.
bool decodePbzxChunk(const PbzxChunk &chunk, const uint8_t *stored,
                     uint8_t *out, std::string &error);

// The size of the chunks of PbzxWriter, that of Apple's streams.
const size_t PbzxChunkSize = 16 << 20;

// Writes what it gets as a pbzx stream: each chunk as an xz stream of its
// own, with a dictionary of 8 MiB, or raw if that would not be smaller. Up to
// 'threads' chunks are compressed at a time (about 130 MiB each); the output
// does not depend on the number.
class PbzxWriter : public compress::Sink {
public:
  PbzxWriter(compress::Sink &output, unsigned threads);
  ~PbzxWriter() override;

  bool write(const uint8_t *data, size_t size) override;

  // Writes the rest of the stream, once, after the last write().
  bool finish(std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_PBZX_H
