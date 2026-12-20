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

#include "common/formats/archive/chunks.h"

#include <memory>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/ordered-pool.h"
#include "common/formats/compress/lzfse.h"

namespace archive {

namespace {

// Keeps the buffers of finished chunks for the next ones. A chunk is up to
// MaxChunkSize bytes; a new vector would be allocated and cleared for each of
// the thousands of chunks. The stock holds at most 'limit' buffers, so the
// memory stays bounded by the number of jobs in flight.
class BufferStock {
public:
  explicit BufferStock(size_t limit) : limit(limit) {}

  // A vector of exactly 'size' bytes with undefined content.
  std::vector<uint8_t> get(size_t size) {
    std::vector<uint8_t> buffer;

    {
      platform::MutexLock lock(mutex);

      if (!stock.empty()) {
        buffer.swap(stock.back());
        stock.pop_back();
      }
    }

    buffer.resize(size);
    return buffer;
  }

  void put(std::vector<uint8_t> &buffer) {
    platform::MutexLock lock(mutex);

    if (stock.size() < limit) {
      stock.push_back(std::vector<uint8_t>());
      stock.back().swap(buffer);
    }
  }

private:
  platform::Mutex mutex;
  std::vector<std::vector<uint8_t>> stock;
  size_t limit;
};

class ChunkJob : public util::OrderedJob {
public:
  ChunkJob(const Source &content, const PbzxChunk &chunk, size_t runIndex,
           size_t index, util::ThreadBudget *budget,
           const ChunkDecoder *decoder, BufferStock *stock)
      : content(content), chunk(chunk), runIndex(runIndex), index(index),
        budget(budget), decoder(decoder), stock(stock), ok(false) {}

  void run() override {
    util::BudgetSlot slot(budget);

    // Compressed input stays on this worker. Sharing its buffer with
    // decoded chunks would clear most of a chunk on each resize.
    static thread_local std::vector<uint8_t> stored;
    const size_t size = static_cast<size_t>(chunk.storedSize);

    if (stored.size() < size)
      stored.resize(size);

    if (content.read(chunk.offset, stored.data(), size, error)) {
      data = stock->get(static_cast<size_t>(chunk.size));
      ok = decoder != nullptr
               ? decoder->decode(chunk, stored.data(), data.data(), error)
               : decodePbzxChunk(chunk, stored.data(), data.data(), error);
    }
  }

  const Source &content;
  PbzxChunk chunk;
  size_t runIndex;
  size_t index;
  util::ThreadBudget *budget;
  const ChunkDecoder *decoder;
  BufferStock *stock;
  bool ok;
  std::string error;
  std::vector<uint8_t> data;
};

// Submits the jobs in order; ends the pool's input when it is done.
void produce(const Source &content, const std::vector<PbzxChunk> &chunks,
             const std::vector<ChunkRun> &runs, util::OrderedPool &pool,
             util::ThreadBudget *budget, const ChunkDecoder *decoder,
             BufferStock *stock) {
  for (size_t r = 0; r < runs.size(); r++) {
    for (size_t c = runs[r].first; c <= runs[r].last; c++) {
      std::unique_ptr<util::OrderedJob> job(new ChunkJob(
          content, chunks[c], r, c - runs[r].first, budget, decoder, stock));

      if (!pool.submit(std::move(job)))
        return;
    }
  }

  pool.close();
}

} // unnamed namespace

ChunkCheck checkChunk(const PbzxChunk &chunk, bool builtin,
                      std::string &error) {
  if (chunk.size > MaxChunkSize || chunk.storedSize > MaxChunkSize) {
    error = "a chunk of the Content is too large";
    return CHUNK_TOO_LARGE;
  }

  if (!builtin || chunk.raw || chunk.kind == 'x' || chunk.kind == 'z')
    return CHUNK_OK;

  if (chunk.kind == 'e') {
    if (compress::lzfseAvailable())
      return CHUNK_OK;

    error = compress::lzfseUnavailableReason();
  } else {
    error = std::string("the compression of this stream (pbz") + chunk.kind +
            ", " + (chunk.kind == '4' ? "LZ4" : "LZBITMAP") +
            ") is not supported";
  }

  return CHUNK_UNSUPPORTED;
}

bool decodeChunks(const Source &content, const std::vector<PbzxChunk> &chunks,
                  const std::vector<ChunkRun> &runs, unsigned threads,
                  ChunkConsumer &consumer, ChunkStats &stats,
                  std::string &error, util::ThreadBudget *budget,
                  const ChunkDecoder *decoder) {
  size_t total = 0;

  for (const ChunkRun &run : runs) {
    if (run.first > run.last || run.last >= chunks.size()) {
      error = "invalid range of chunks";
      return false;
    }

    for (size_t c = run.first; c <= run.last; c++) {
      if (checkChunk(chunks[c], decoder == nullptr, error) != CHUNK_OK)
        return false;
    }

    total += run.last - run.first + 1;
  }

  if (total == 0)
    return true;

  if (threads < 1)
    threads = 1;

  // Declared before the pool: the jobs of the pool use it until the pool is
  // gone.
  BufferStock stock(threads + 2);
  util::OrderedPool pool(threads, threads + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  platform::Thread producer;

  if (!producer.start([&]() {
        produce(content, chunks, runs, pool, budget, decoder, &stock);
      })) {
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

    stock.put(job.data);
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

} // namespace archive
