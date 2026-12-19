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

#include "extract/pump.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/base/util/format.h"
#include "common/base/util/worker-pool.h"
#include "extract/tarballs.h"

namespace extract {

namespace {

// A file that is at most this large is read by the thread that runs the job;
// a larger one is read when its turn comes.
const uint64_t PrefetchLimit = 4u << 20;
// The bytes that the jobs of the files hold at most.
const size_t JobsPerSlot = 4;

} // unnamed namespace

PumpJob::PumpJob(util::ThreadBudget &budget, uint64_t id)
    : loaded(false), ok(true), budget(budget) {
  entry.headerOffset = id;
}

void PumpJob::run() {
  const bool symlink = entry.isSymlink();

  if (!symlink && (!entry.isRegular() || entry.size == 0 ||
                   entry.size > PrefetchLimit))
    return;

  util::BudgetSlot slot(&budget);

  if (symlink) {
    std::string target;
    ok = readLinkTarget(target, error);
    data.assign(target.begin(), target.end());
    entry.size = data.size();
  } else {
    data.resize(static_cast<size_t>(entry.size));
    ok = readFileAt(0, data.data(), data.size(), error);
  }

  loaded = ok;
}

bool writeWalkedTarballs(const Index &index, const Plan &plan,
                         const ExtractOptions &options,
                         const WalkFunction &walk,
                         std::vector<std::string> &created, uint64_t &files,
                         uint64_t &bytes, std::string &error) {
  // -j is the number of threads that read files, decode or compress.
  const unsigned slots = std::max(1u, options.jobs);
  util::ThreadBudget budget(slots);
  util::WorkerPool blocks(budget, slots, slots + 2);

  if (blocks.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  TarballSet tarballs(index, plan, options, blocks);
  const size_t first = created.size();

  struct AbortOnFailure {
    explicit AbortOnFailure(util::WorkerPool &pool) : pool(pool), ok(false) {}
    ~AbortOnFailure() {
      if (!ok)
        pool.abort();
    }

    util::WorkerPool &pool;
    bool ok;
  } guard(blocks);

  if (!tarballs.open(created, error))
    return false;

  tarballs.describe(budget);
  uint64_t totalBytes = 0;

  for (const OutputPlan &output : plan.outputs)
    totalBytes += output.package ? 0 : output.bytes;

  util::OrderedPool pool(slots, slots * JobsPerSlot + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  bool walked = true;
  std::string walkError;
  platform::Thread producer;

  if (!producer.start([&]() {
        walked = walk(budget, pool, walkError);
        pool.close();
      })) {
    error = "cannot start a thread";
    return false;
  }

  Router &router = tarballs.router();
  const std::chrono::steady_clock::time_point started =
      std::chrono::steady_clock::now();
  bool ok = true;

  for (;;) {
    std::unique_ptr<util::OrderedJob> base = pool.take();

    if (!base)
      break;

    PumpJob &job = static_cast<PumpJob &>(*base);
    archive::CpioEntry &entry = job.entry;

    if (!job.ok) {
      error = entry.name + ": " + job.error;
      ok = false;
      break;
    }

    files++;
    bytes += entry.isRegular() ? entry.size : 0;
    const archive::CpioHandler::Action action = router.entry(entry);

    if (router.hasFailed()) {
      error = router.message();
      ok = false;
      break;
    }

    if (action == archive::CpioHandler::READ_DATA) {
      bool good = true;

      if (job.loaded) {
        good = router.data(entry, job.data.data(), job.data.size());
      } else {
        // A file that is too large for the job: read here, in pieces.
        std::vector<uint8_t> piece(1u << 20);

        for (uint64_t pos = 0; good && pos < entry.size;) {
          const size_t part = static_cast<size_t>(
              std::min<uint64_t>(piece.size(), entry.size - pos));

          // The slot is not held across router.data(): that call can block in
          // WorkerPool::submit(), and a pool worker needs a slot to take the
          // job that would unblock it.
          {
            util::BudgetSlot slot(&budget);
            good = job.readFileAt(pos, piece.data(), part, error);
          }

          good = good && router.data(entry, piece.data(), part);
          pos += part;
        }
      }

      if (!good) {
        if (router.hasFailed())
          error = router.message();
        else if (error.empty())
          error = entry.name + ": cannot read the file";

        ok = false;
        break;
      }
    }

    if (!router.entryEnd(entry)) {
      error = router.message();
      ok = false;
      break;
    }

    if (tarballs.due()) {
      const double elapsed = std::chrono::duration<double>(
          std::chrono::steady_clock::now() - started).count();
      char text[128];
      snprintf(text, sizeof(text), "  Extracting: %u%% (%s of %s), %s/s",
               static_cast<unsigned>(
                   totalBytes == 0
                       ? 100
                       : std::min<uint64_t>(100, bytes * 100 / totalBytes)),
               util::formatBytes(bytes).c_str(),
               util::formatBytes(totalBytes).c_str(),
               util::formatBytes(
                   elapsed > 0 ? static_cast<uint64_t>(bytes / elapsed) : 0)
                   .c_str());
      tarballs.show(text);
    }
  }

  if (!ok)
    pool.abort();

  producer.join();

  if (!ok)
    return false;

  if (!walked) {
    error = walkError;
    return false;
  }

  if (!tarballs.finish(created, first, error))
    return false;

  guard.ok = true;
  return true;
}

} // namespace extract
