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

#include "extract/extractor.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <set>

#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/base/util/thread-budget.h"
#include "common/base/util/worker-pool.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/xz.h"
#include "extract/entry-reader.h"
#include "extract/output.h"
#include "extract/router.h"
#include "extract/tarballs.h"
#include "sdk/additions.h"
#include "sdk/path.h"

namespace extract {

namespace {

class ExtractConsumer : public archive::ChunkConsumer {
public:
  ExtractConsumer(const Index &index, Router &router, EntryReader &reader,
                  const std::vector<archive::ChunkRun> &runs, bool fullScan,
                  TarballSet *tarballs, size_t totalChunks)
      : index(index), router(router), runs(runs), fullScan(fullScan),
        tarballs(tarballs), totalChunks(totalChunks), doneChunks(0),
        decodedBytes(0), started(std::chrono::steady_clock::now()),
        reader(reader), skip(0) {}

  bool beginRun(size_t run, std::string &error) override {
    const size_t first = runs[run].first;
    // A full scan starts at the beginning of the stream, which is the start of
    // its first chunk.
    uint64_t start = index.chunks[first].start;

    if (!fullScan) {
      start = index.firstHeader[first];

      if (start == NoHeader) {
        error = "no cpio header starts in a chunk that was selected";
        return false;
      }
    }

    skip = static_cast<size_t>(start - index.chunks[first].start);
    reader.start(start);
    return true;
  }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &error) override {
    doneChunks++;
    decodedBytes += data.size();
    showProgress();

    if (!reader.feed(data.data() + skip, data.size() - skip, error))
      return false;

    skip = 0;
    return !router.hasFailed() || fail(error);
  }

  bool endRun(size_t, std::string &error) override {
    if (router.hasFailed())
      return fail(error);

    if (!router.idle()) {
      error = "an entry was cut off by chunks that were skipped";
      return false;
    }

    return !fullScan || reader.complete(error);
  }

private:
  bool fail(std::string &error) {
    error = router.message();
    return false;
  }

  // The progress: the tarballs say when it is time to show it again.
  void showProgress() {
    if (tarballs == nullptr || !tarballs->due())
      return;

    const double elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - started).count();
    char text[128];
    snprintf(
        text, sizeof(text),
        "  Extracting: %u%% (%llu of %llu chunks), "
        "%s/s",
        static_cast<unsigned>(
            totalChunks == 0 ? 100 : doneChunks * 100 / totalChunks),
        static_cast<unsigned long long>(doneChunks),
        static_cast<unsigned long long>(totalChunks),
        util::formatBytes(
            elapsed > 0 ? static_cast<uint64_t>(decodedBytes / elapsed) : 0)
            .c_str());
    tarballs->show(text);
  }

  const Index &index;
  Router &router;
  const std::vector<archive::ChunkRun> &runs;
  bool fullScan;
  TarballSet *tarballs;
  uint64_t totalChunks;
  uint64_t doneChunks;
  uint64_t decodedBytes;
  std::chrono::steady_clock::time_point started;
  EntryReader &reader;
  size_t skip;
};

// Writes all tarballs in one pass over the chunks. The tarballs are encoded
// by 'pool'; if this fails, the pool is aborted before the files are closed,
// so that the queued blocks are not compressed for nothing.
bool extractAll(const archive::Source &content, const Index &index,
                const Plan &plan, const ExtractOptions &options,
                util::ThreadBudget &budget, util::WorkerPool &pool,
                archive::ChunkStats &stats, std::vector<std::string> &created,
                std::string &error) {
  TarballSet tarballs(index, plan, options, pool);

  struct AbortOnFailure {
    explicit AbortOnFailure(util::WorkerPool &pool) : pool(pool), ok(false) {}
    ~AbortOnFailure() {
      if (!ok)
        pool.abort();
    }

    util::WorkerPool &pool;
    bool ok;
  } guard(pool);

  const size_t first = created.size();

  if (!tarballs.open(created, error))
    return false;

  const uint64_t wanted = tarballs.directoryMask();
  std::vector<archive::ChunkRun> runs;

  // The first chunk of each stream, and the end of the last one.
  std::vector<size_t> streams(index.streams);

  if (streams.empty())
    streams.push_back(0);

  streams.push_back(index.chunks.size());

  for (size_t s = 0; s + 1 < streams.size(); s++) {
    if (options.fullScan) {
      runs.push_back(archive::ChunkRun(streams[s], streams[s + 1] - 1));
      continue;
    }

    for (size_t c = streams[s]; c < streams[s + 1]; c++) {
      if ((index.masks[c] & wanted) == 0)
        continue;

      if (!runs.empty() && runs.back().last + 1 == c && c != streams[s])
        runs.back().last = c;
      else
        runs.push_back(archive::ChunkRun(c, c));
    }
  }

  size_t totalChunks = 0;

  for (const archive::ChunkRun &run : runs)
    totalChunks += run.last - run.first + 1;

  Reporter *reporter = options.reporter;
  tarballs.describe(budget);

  if (reporter != nullptr)
    reporter->line(DEBUG, "Chunk runs: " + std::to_string(runs.size()) +
                              ", chunks to decode: " +
                              std::to_string(totalChunks) + " of " +
                              std::to_string(index.chunks.size()));

  std::unique_ptr<EntryReader> reader =
      options.appleArchive
          ? makeAarEntryReader(tarballs.router(), options.entryTime)
          : makeCpioEntryReader(tarballs.router(), options.mapper);
  ExtractConsumer consumer(index, tarballs.router(), *reader, runs,
                           options.fullScan,
                           reporter != nullptr ? &tarballs : nullptr,
                           totalChunks);

  // Decoding takes a small part of the work, so half as many decoder threads
  // as slots are enough; each holds a decoded chunk of 16 MiB.
  const unsigned decoders = std::max(1u, budget.slots() / 2);

  if (!archive::decodeChunks(content, index.chunks, runs, decoders, consumer,
                             stats, error, &budget, options.decoder))
    return false;

  if (!tarballs.finish(created, first, error))
    return false;

  guard.ok = true;
  return true;
}

} // unnamed namespace

bool extractSdks(const archive::Source &content, const Index &index,
                 const Plan &plan, const ExtractOptions &options,
                 archive::ChunkStats &stats, std::vector<std::string> &created,
                 std::string &error) {
  if (!util::makeDirectories(options.outputDir)) {
    error = "cannot make the directory " + options.outputDir;
    return false;
  }

  if (options.format == FORMAT_GZ ? options.level < compress::GzipMinLevel ||
                                        options.level > compress::GzipMaxLevel
                                  : compress::xzBlockSize(options.level) == 0) {
    error = "invalid compression level";
    return false;
  }

  // -j is the number of threads that decode or encode together. They share
  // the slots of one budget: the decoders of the chunks and the encoders of
  // the xz blocks of all tarballs, whichever has work. The thread that
  // checks the SHA-1 is one of the -j. Up to two more blocks than there are
  // slots wait for an encoder.
  const unsigned hashThreads = options.hashing && options.jobs > 1 ? 1 : 0;
  const unsigned slots = std::max(1u, options.jobs - hashThreads);
  util::ThreadBudget budget(slots);
  util::WorkerPool pool(budget, slots, slots + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  return extractAll(content, index, plan, options, budget, pool, stats,
                    created, error);
}

} // namespace extract
