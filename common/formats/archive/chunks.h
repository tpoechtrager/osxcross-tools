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

#ifndef COMMON_FORMATS_ARCHIVE_CHUNKS_H
#define COMMON_FORMATS_ARCHIVE_CHUNKS_H

// Decodes the chunks of a pbzx stream on several threads and hands them on
// in order. One thread submits the chunks to a util::OrderedPool, which
// reads and decodes them on its workers; the calling thread takes them out in
// the order of the stream. The pool holds a few more chunks than there are
// workers, so the memory is about that many times the size of a chunk.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/thread-budget.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/source.h"

namespace archive {

// A range of chunks, both ends included. Runs are decoded in the order of
// the list.
struct ChunkRun {
  ChunkRun(size_t first, size_t last) : first(first), last(last) {}

  size_t first;
  size_t last;
};

struct ChunkStats {
  ChunkStats() : chunks(0), storedBytes(0), decodedBytes(0) {}

  uint64_t chunks;
  uint64_t storedBytes;
  uint64_t decodedBytes;
};

// How a chunk is decoded, if it is not a pbzx chunk: the segments of an .aea
// file are put through the same decoders as pbzx chunks and use their
// PbzxChunk description. It can be called by several threads at once.
class ChunkDecoder {
public:
  virtual ~ChunkDecoder() {}

  // 'stored' holds chunk.storedSize bytes, 'out' has room for chunk.size.
  virtual bool decode(const PbzxChunk &chunk, const uint8_t *stored,
                      uint8_t *out, std::string &error) const = 0;
};

class ChunkConsumer {
public:
  virtual ~ChunkConsumer() {}

  // The first chunk of a run follows.
  virtual bool beginRun(size_t run, std::string &error) = 0;

  // The decoded bytes of a chunk, in the order of the stream within a run.
  virtual bool chunk(size_t run, size_t index, const std::vector<uint8_t> &data,
                     std::string &error) = 0;

  // All chunks of the run were delivered.
  virtual bool endRun(size_t run, std::string &error) = 0;
};

// The largest chunk that the tool decodes, stored or decoded (the .xip files
// have 16 MiB).
const uint64_t MaxChunkSize = 256u << 20;

// Checks both lengths before narrowing them or allocating buffers. With
// the built-in decoder, also checks the compression of non-raw chunks.
// On failure 'error' names the limit or the unavailable compression.
enum ChunkCheck { CHUNK_OK, CHUNK_TOO_LARGE, CHUNK_UNSUPPORTED };
ChunkCheck checkChunk(const PbzxChunk &chunk, bool builtin,
                      std::string &error);

// Decodes the chunks of the runs with 'threads' workers and passes them to
// the consumer. 'content' is the source that the chunk offsets refer to. A
// worker decodes only while it holds a slot of 'budget' (if there is one).
// Stops at the first error of a chunk or of the consumer. 'decoder' decodes
// the chunks if it is not null (else they are pbzx chunks).
bool decodeChunks(const Source &content, const std::vector<PbzxChunk> &chunks,
                  const std::vector<ChunkRun> &runs, unsigned threads,
                  ChunkConsumer &consumer, ChunkStats &stats,
                  std::string &error, util::ThreadBudget *budget = nullptr,
                  const ChunkDecoder *decoder = nullptr);

} // namespace archive

#endif // COMMON_FORMATS_ARCHIVE_CHUNKS_H
