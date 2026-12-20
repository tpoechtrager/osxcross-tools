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

// The pbzx stream, the Content of an Xcode .xip: the cpio archive in chunks
// that are compressed on their own. The layout (all numbers big-endian):
//
//   "pbzx", u64 flags (0x01000000 in all .xip files that were seen)
//   then until the end: u64 size, u64 stored size, the stored bytes
//
// The "flags" are the size of the chunks (16 MiB in an .xip). Apple Archive
// streams that "aa archive -a <algorithm>" writes have the same layout with
// another letter in the magic and 4 MiB chunks: "pbze" (LZFSE), "pbzz"
// (zlib), "pbz4" (LZ4), "pbzb" (LZBITMAP) and "pbzx" (xz, as here); an
// uncompressed Apple Archive stream has no such layout. The chunks of the
// first three are read here (LZFSE with the library), those of LZ4 and
// LZBITMAP are listed but not decoded.
//
// 'size' is the number of bytes after decoding, which is 16 MiB for all
// chunks but the last. A chunk is an xz stream, or raw (the bytes as they
// are) if its stored size equals its size, which is what the writer does for
// data that does not compress. Chunks can be listed without decoding any of
// them, and each can be decoded alone.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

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

// Reads the header and the headers of all chunks, and nothing else. Fails
// if the magic is wrong, if a chunk header is cut off, if a chunk has no
// data or more than PbzxMaxChunkSize bytes, or if its stored bytes are not
// inside the source. The source must end with the last chunk (a XAR file
// that is the Content: use a SliceSource).
bool listPbzxChunks(const Source &source, std::vector<PbzxChunk> &chunks,
                    std::string &error);

// Decodes one chunk. 'stored' holds chunk.storedSize bytes and 'out' has room
// for chunk.size bytes. Fails if the data is corrupt, or does not decode to
// exactly chunk.size bytes. It can be called by several threads at once.
bool decodePbzxChunk(const PbzxChunk &chunk, const uint8_t *stored,
                     uint8_t *out, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_PBZX_H
