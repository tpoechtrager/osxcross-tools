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

#ifndef XC_SDK_GEN_EXTRACT_CHUNKS_H
#define XC_SDK_GEN_EXTRACT_CHUNKS_H

// Decodes the chunks of a pbzx stream on several threads and hands them on
// in order. One thread submits the chunks to a util::OrderedPool, which
// reads and decodes them on its workers; the calling thread takes them out in
// the order of the stream. The pool holds a few more chunks than there are
// workers, so the memory is about that many times the size of a chunk.

#include <cstdint>
#include <string>
#include <vector>

#include "archive/pbzx.h"
#include "archive/source.h"
#include "extract/thread-budget.h"

namespace extract {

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

class ChunkConsumer {
public:
  virtual ~ChunkConsumer() {}

  // The first chunk of a run follows.
  virtual bool beginRun(size_t run, std::string &error) = 0;

  // The decoded bytes of a chunk, in the order of the stream within a run.
  virtual bool chunk(size_t run, size_t index,
                     const std::vector<uint8_t> &data,
                     std::string &error) = 0;

  // All chunks of the run were delivered.
  virtual bool endRun(size_t run, std::string &error) = 0;
};

// The largest chunk that the tool decodes (the .xip files have 16 MiB).
const uint64_t MaxChunkSize = 256u << 20;

// Decodes the chunks of the runs with 'threads' workers and passes them to
// the consumer. 'content' is the source that the chunk offsets refer to. A
// worker decodes only while it holds a slot of 'budget' (if there is one).
// Stops at the first error of a chunk or of the consumer.
bool decodeChunks(const archive::Source &content,
                  const std::vector<archive::PbzxChunk> &chunks,
                  const std::vector<ChunkRun> &runs, unsigned threads,
                  ChunkConsumer &consumer, ChunkStats &stats,
                  std::string &error, ThreadBudget *budget = nullptr);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_CHUNKS_H
