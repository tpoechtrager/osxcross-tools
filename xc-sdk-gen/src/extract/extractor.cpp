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

#include "archive/cpio.h"
#include "common/util/file.h"
#include "compress/xz.h"
#include "extract/block-pool.h"
#include "extract/output.h"
#include "extract/router.h"
#include "extract/thread-budget.h"
#include "sdk/additions.h"
#include "sdk/path.h"

namespace extract {

namespace {

class ExtractConsumer : public ChunkConsumer {
public:
  ExtractConsumer(const Index &index, Router &router,
                  const std::vector<ChunkRun> &runs, bool fullScan,
                  Reporter *reporter, size_t totalChunks)
      : index(index), router(router), runs(runs), fullScan(fullScan),
        reporter(reporter), totalChunks(totalChunks), doneChunks(0),
        decodedBytes(0), started(std::chrono::steady_clock::now()),
        reader(router), skip(0) {}

  bool beginRun(size_t run, std::string &error) override {
    const size_t first = runs[run].first;
    uint64_t start = 0;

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

    if (fullScan && !reader.finished() && !reader.stopped()) {
      error = "the cpio archive in the Content has no end";
      return false;
    }

    return true;
  }

private:
  bool fail(std::string &error) {
    error = router.message();
    return false;
  }

  // The progress line, at most ten times a second.
  void showProgress() {
    if (reporter == nullptr || !reporter->hasProgressLine())
      return;

    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();

    // The first chunk shows the line at once.
    if (doneChunks > 1 && now - lastShown < std::chrono::milliseconds(100))
      return;

    lastShown = now;
    const double elapsed =
        std::chrono::duration<double>(now - started).count();
    char text[128];
    snprintf(text, sizeof(text), "  Extracting: %u%% (%llu of %llu chunks), "
                                 "%s/s",
             static_cast<unsigned>(totalChunks == 0
                                       ? 100
                                       : doneChunks * 100 / totalChunks),
             static_cast<unsigned long long>(doneChunks),
             static_cast<unsigned long long>(totalChunks),
             formatBytes(elapsed > 0
                             ? static_cast<uint64_t>(decodedBytes / elapsed)
                             : 0).c_str());
    reporter->progress(text);
  }

  const Index &index;
  Router &router;
  const std::vector<ChunkRun> &runs;
  bool fullScan;
  Reporter *reporter;
  uint64_t totalChunks;
  uint64_t doneChunks;
  uint64_t decodedBytes;
  std::chrono::steady_clock::time_point started;
  std::chrono::steady_clock::time_point lastShown;
  archive::CpioReader reader;
  size_t skip;
};

// Writes all tarballs in one pass over the chunks. The tarballs are encoded
// by 'pool'; if this fails, the pool is aborted before the files are closed,
// so that the queued blocks are not compressed for nothing.
bool extractAll(const archive::Source &content, const Index &index,
                const Plan &plan, const ExtractOptions &options,
                ThreadBudget &budget, BlockPool &pool, ChunkStats &stats,
                std::vector<std::string> &created, std::string &error) {
  std::vector<std::unique_ptr<Target> > targets = makeTargets(index, plan);
  uint64_t wanted = 0;

  for (const OutputPlan &output : plan.outputs)
    wanted |= 1ull << output.directory;

  struct AbortOnFailure {
    explicit AbortOnFailure(BlockPool &pool) : pool(pool), ok(false) {}
    ~AbortOnFailure() {
      if (!ok)
        pool.abort();
    }

    BlockPool &pool;
    bool ok;
  } guard(pool);

  Router router(targets, index, plan.app, options);
  const size_t createdBefore = created.size();
  const size_t blockSize =
      static_cast<size_t>(compress::xzBlockSize(options.level));

  for (size_t i = 0; i < targets.size(); i++) {
    Target &target = *targets[i];
    target.file.reset(new OutputFile(pool, options.level, blockSize));
    const std::string path =
        util::joinPath(options.outputDir, target.plan->fileName);

    if (!target.file->open(path, error))
      return false;

    created.push_back(path);
  }

  std::vector<ChunkRun> runs;

  if (options.fullScan) {
    runs.push_back(ChunkRun(0, index.chunks.size() - 1));
  } else {
    for (size_t c = 0; c < index.chunks.size(); c++) {
      if ((index.masks[c] & wanted) == 0)
        continue;

      if (!runs.empty() && runs.back().last + 1 == c)
        runs.back().last = c;
      else
        runs.push_back(ChunkRun(c, c));
    }
  }

  size_t totalChunks = 0;

  for (const ChunkRun &run : runs)
    totalChunks += run.last - run.first + 1;

  Reporter *reporter = options.reporter;

  if (reporter != nullptr) {
    const uint64_t blockSize64 = blockSize;
    // The blocks that are being filled (one for each tarball), the two blocks
    // beyond the slots that wait for an encoder, and the index, and for each
    // slot: the state of an encoder, its block, and the decoded chunks that
    // belong to a slot (two of 16 MiB). Within 10% of what was measured with
    // Xcode 27.3.
    const uint64_t estimate =
        (targets.size() + 2) * blockSize64 + (60u << 20) +
        budget.slots() * (compress::xzEncoderMemory(options.level) +
                          blockSize64 + (32u << 20));
    reporter->line(VERBOSE,
                   "Threads: " + std::to_string(options.jobs) +
                       " (decoding the chunks and compressing the blocks "
                       "share " + std::to_string(budget.slots()) +
                       "), xz blocks of " +
                       std::to_string(blockSize64 >> 20) +
                       " MiB, memory: about " + formatBytes(estimate) +
                       " at most");
    reporter->line(DEBUG, "Chunk runs: " + std::to_string(runs.size()) +
                              ", chunks to decode: " +
                              std::to_string(totalChunks) + " of " +
                              std::to_string(index.chunks.size()));
  }

  ExtractConsumer consumer(index, router, runs, options.fullScan, reporter,
                           totalChunks);

  // Decoding takes a small part of the work, so half as many decoder threads
  // as slots are enough; each holds a decoded chunk of 16 MiB.
  const unsigned decoders = std::max(1u, budget.slots() / 2);

  if (!decodeChunks(content, index.chunks, runs, decoders, consumer, stats,
                    error, &budget))
    return false;

  for (size_t i = 0; i < targets.size(); i++) {
    if (!router.finishTarget(*targets[i])) {
      error = router.message();
      return false;
    }
  }

  // All last blocks go to the pool before the first wait.
  for (size_t i = 0; i < targets.size(); i++) {
    if (!targets[i]->file->flush(error))
      return false;
  }

  for (size_t i = 0; i < targets.size(); i++) {
    if (!targets[i]->file->finish(error))
      return false;

    if (reporter != nullptr) {
      const OutputFile &file = *targets[i]->file;
      const uint64_t before = file.tar().bytesWritten();
      const uint64_t entries = file.tar().entryCount();
      reporter->line(NORMAL, "Wrote " + created[createdBefore + i] + " (" +
                                 formatBytes(file.fileBytes()) + ", " +
                                 std::to_string(entries) + " entries)");
      char ratio[32];
      snprintf(ratio, sizeof(ratio), "%.1f%%",
               before == 0 ? 0.0 : 100.0 * file.fileBytes() / before);
      reporter->line(VERBOSE,
                     "  " + targets[i]->plan->fileName + ": " +
                         formatBytes(before) + " of tar data, compressed to " +
                         formatBytes(file.fileBytes()) + " (" + ratio + ")");
    }
  }

  guard.ok = true;
  return true;
}

} // unnamed namespace

bool extractSdks(const archive::Source &content, const Index &index,
                 const Plan &plan, const ExtractOptions &options,
                 ChunkStats &stats, std::vector<std::string> &created,
                 std::string &error) {
  if (!util::makeDirectories(options.outputDir)) {
    error = "cannot make the directory " + options.outputDir;
    return false;
  }

  if (compress::xzBlockSize(options.level) == 0) {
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
  ThreadBudget budget(slots);
  BlockPool pool(budget, slots, slots + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  return extractAll(content, index, plan, options, budget, pool, stats,
                    created, error);
}

} // namespace extract
