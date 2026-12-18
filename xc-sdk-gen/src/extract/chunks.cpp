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

#include "extract/chunks.h"

#include <memory>

#include "common/platform/platform.h"
#include "common/util/ordered-pool.h"

namespace extract {

namespace {

class ChunkJob : public util::OrderedJob {
public:
  ChunkJob(const archive::Source &content, const archive::PbzxChunk &chunk,
           size_t runIndex, size_t index, ThreadBudget *budget,
           const ChunkDecoder *decoder)
      : content(content), chunk(chunk), runIndex(runIndex), index(index),
        budget(budget), decoder(decoder), ok(false) {}

  void run() override {
    BudgetSlot slot(budget);
    std::vector<uint8_t> stored(static_cast<size_t>(chunk.storedSize));

    if (!content.read(chunk.offset, stored.data(), stored.size(), error))
      return;

    data.resize(static_cast<size_t>(chunk.size));
    ok = decoder != nullptr
             ? decoder->decode(chunk, stored.data(), data.data(), error)
             : archive::decodePbzxChunk(chunk, stored.data(), data.data(),
                                        error);
  }

  const archive::Source &content;
  archive::PbzxChunk chunk;
  size_t runIndex;
  size_t index;
  ThreadBudget *budget;
  const ChunkDecoder *decoder;
  bool ok;
  std::string error;
  std::vector<uint8_t> data;
};

// Submits the jobs in order; ends the pool's input when it is done.
void produce(const archive::Source &content,
             const std::vector<archive::PbzxChunk> &chunks,
             const std::vector<ChunkRun> &runs, util::OrderedPool &pool,
             ThreadBudget *budget, const ChunkDecoder *decoder) {
  for (size_t r = 0; r < runs.size(); r++) {
    for (size_t c = runs[r].first; c <= runs[r].last; c++) {
      std::unique_ptr<util::OrderedJob> job(
          new ChunkJob(content, chunks[c], r, c - runs[r].first, budget,
                       decoder));

      if (!pool.submit(std::move(job)))
        return;
    }
  }

  pool.close();
}

} // unnamed namespace

bool decodeChunks(const archive::Source &content,
                  const std::vector<archive::PbzxChunk> &chunks,
                  const std::vector<ChunkRun> &runs, unsigned threads,
                  ChunkConsumer &consumer, ChunkStats &stats,
                  std::string &error, ThreadBudget *budget,
                  const ChunkDecoder *decoder) {
  size_t total = 0;

  for (const ChunkRun &run : runs) {
    if (run.first > run.last || run.last >= chunks.size()) {
      error = "invalid range of chunks";
      return false;
    }

    for (size_t c = run.first; c <= run.last; c++) {
      if (chunks[c].size > MaxChunkSize) {
        error = "a chunk of the Content is too large";
        return false;
      }
    }

    total += run.last - run.first + 1;
  }

  if (total == 0)
    return true;

  if (threads < 1)
    threads = 1;

  util::OrderedPool pool(threads, threads + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  platform::Thread producer;

  if (!producer.start(
          [&]() { produce(content, chunks, runs, pool, budget, decoder); })) {
    error = "cannot start a thread";
    return false;
  }

  bool ok = true;
  bool started = false;
  size_t currentRun = 0;
  size_t taken = 0;

  while (ok) {
    std::unique_ptr<util::OrderedJob> base = pool.take();

    if (!base)
      break;

    ChunkJob &job = static_cast<ChunkJob &>(*base);
    taken++;

    if (!job.ok) {
      error = job.error.empty() ? "cannot decode a chunk" : job.error;
      ok = false;
      break;
    }

    if (!started || job.runIndex != currentRun) {
      if (started && !consumer.endRun(currentRun, error)) {
        ok = false;
        break;
      }

      currentRun = job.runIndex;
      started = true;

      if (!consumer.beginRun(currentRun, error)) {
        ok = false;
        break;
      }
    }

    stats.chunks++;
    stats.storedBytes += job.chunk.storedSize;
    stats.decodedBytes += job.chunk.size;

    if (!consumer.chunk(job.runIndex, job.index, job.data, error)) {
      ok = false;
      break;
    }
  }

  if (!ok)
    pool.abort();

  producer.join();

  if (ok && started && !consumer.endRun(currentRun, error))
    ok = false;

  if (ok && taken != total) {
    error = "the decoding was interrupted";
    ok = false;
  }

  return ok;
}

} // namespace extract
