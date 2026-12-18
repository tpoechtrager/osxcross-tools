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

#include "extract/tarballs.h"

#include <cstdio>

#include "common/util/file.h"
#include "compress/xz.h"

namespace extract {

TarballSet::TarballSet(const Index &index, const Plan &plan,
                       const ExtractOptions &options, BlockPool &pool)
    : options(options), pool(pool),
      targets(makeTargets(index, plan)),
      entries(new Router(targets, index, plan.app, options)),
      blockSize(static_cast<size_t>(compress::xzBlockSize(options.level))),
      shownOnce(false) {}

uint64_t TarballSet::directoryMask() const {
  uint64_t mask = 0;

  for (const std::unique_ptr<Target> &target : targets)
    mask |= 1ull << target->directory;

  return mask;
}

bool TarballSet::open(std::vector<std::string> &created, std::string &error) {
  for (std::unique_ptr<Target> &target : targets) {
    target->file.reset(new OutputFile(pool, options.level, blockSize));
    const std::string path =
        util::joinPath(options.outputDir, target->plan->fileName);

    if (!target->file->open(path, error))
      return false;

    created.push_back(path);
  }

  rates.assign(targets.size(), Rate());
  Reporter *reporter = options.reporter;

  // With a table, a tarball waits until it has data.
  if (reporter != nullptr && reporter->liveTable()) {
    for (const std::unique_ptr<Target> &target : targets) {
      const int row = reporter->rowOf(target->plan->name);

      if (row >= 0)
        reporter->setRow(static_cast<size_t>(row), "waiting");
    }
  }

  return true;
}

namespace {

// "writing  1.20 GB -> 74.1 MB  108 MB/s"
std::string rowState(const std::string &state, uint64_t tar, uint64_t packed,
                     double perSecond) {
  std::string tarText = formatBytes(tar);
  std::string packedText = formatBytes(packed);

  return state + std::string(state.size() < 8 ? 8 - state.size() : 0, ' ') +
         std::string(tarText.size() < 8 ? 8 - tarText.size() : 0, ' ') +
         tarText + " -> " +
         std::string(packedText.size() < 8 ? 8 - packedText.size() : 0, ' ') +
         packedText + "  " +
         (perSecond >= 1 ? formatBytes(static_cast<uint64_t>(perSecond)) + "/s"
                         : std::string("-"));
}

} // unnamed namespace

bool TarballSet::due() {
  Reporter *reporter = options.reporter;

  if (reporter == nullptr || !reporter->hasProgressLine())
    return false;

  const std::chrono::steady_clock::time_point now =
      std::chrono::steady_clock::now();
  const std::chrono::milliseconds wait(reporter->liveTable() ? 250 : 100);

  if (shownOnce && now - lastShown < wait)
    return false;

  lastShown = now;
  shownOnce = true;
  return true;
}

void TarballSet::show(const std::string &total) {
  Reporter *reporter = options.reporter;

  if (reporter == nullptr)
    return;

  if (reporter->liveTable()) {
    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();

    for (size_t i = 0; i < targets.size(); i++) {
      const int row = reporter->rowOf(targets[i]->plan->name);
      const OutputFile &file = *targets[i]->file;
      const uint64_t tar = file.tar().bytesWritten();

      if (row < 0)
        continue;

      if (tar == 0) {
        reporter->setRow(static_cast<size_t>(row), "waiting");
        continue;
      }

      // The speed of the tar data over about a second.
      Rate &rate = rates[i];
      const double elapsed =
          std::chrono::duration<double>(now - rate.time).count();

      if (rate.bytes == 0 || elapsed >= 1.0) {
        if (rate.bytes != 0)
          rate.perSecond = (tar - rate.bytes) / elapsed;

        rate.time = now;
        rate.bytes = tar;
      }

      reporter->setRow(static_cast<size_t>(row),
                       rowState("writing", tar, file.fileBytes(),
                                rate.perSecond));
    }
  }

  reporter->progress(total);
}

void TarballSet::describe(const ThreadBudget &budget) const {
  Reporter *reporter = options.reporter;

  if (reporter == nullptr)
    return;

  const uint64_t blockSize64 = blockSize;
  // The blocks that are being filled (one for each tarball), the two blocks
  // beyond the slots that wait for an encoder, and the index, and for each
  // slot: the state of an encoder, its block, and the decoded data that
  // belongs to a slot (two chunks of 16 MiB). Within 10% of what was
  // measured with Xcode 27.3.
  const uint64_t estimate =
      (targets.size() + 2) * blockSize64 + (60u << 20) +
      budget.slots() * (compress::xzEncoderMemory(options.level) +
                        blockSize64 + (32u << 20));
  reporter->line(VERBOSE,
                 "Threads: " + std::to_string(options.jobs) +
                     " (decoding and compressing the blocks share " +
                     std::to_string(budget.slots()) + "), xz blocks of " +
                     formatBinary(blockSize64) +
                     ", memory: about " + formatBytes(estimate) +
                     " at most");
}

bool TarballSet::finish(const std::vector<std::string> &created,
                        size_t first, std::string &error) {
  for (std::unique_ptr<Target> &target : targets) {
    if (!entries->finishTarget(*target)) {
      error = entries->message();
      return false;
    }
  }

  // All last blocks go to the pool before the first wait.
  for (std::unique_ptr<Target> &target : targets) {
    if (!target->file->flush(error))
      return false;
  }

  Reporter *reporter = options.reporter;

  if (reporter != nullptr) {
    // The last blocks of every tarball are in the pool now.
    size_t first = 0;

    for (const std::unique_ptr<Target> &target : targets)
      first += target->file->blocksLeft();

    waitWithNotice(
        *reporter, "Finishing the tarballs",
        [this]() {
          for (const std::unique_ptr<Target> &target : targets) {
            if (target->file->blocksLeft() != 0)
              return false;
          }

          return true;
        },
        [this, first]() {
          size_t left = 0;

          for (const std::unique_ptr<Target> &target : targets)
            left += target->file->blocksLeft();

          return first == 0 ? 1.0
                            : 1.0 - static_cast<double>(left) /
                                        static_cast<double>(first);
        });
  }

  for (std::unique_ptr<Target> &target : targets) {
    if (!target->file->finish(error))
      return false;
  }

  if (reporter == nullptr)
    return true;

  // The average speed of the tar data of each tarball while it was written.
  std::vector<double> speed;

  for (size_t i = 0; i < targets.size(); i++) {
    const OutputFile &file = *targets[i]->file;
    const double seconds = file.activeSeconds();
    speed.push_back(seconds > 0 ? file.tar().bytesWritten() / seconds : 0);

    if (reporter->liveTable()) {
      const int row = reporter->rowOf(targets[i]->plan->name);

      if (row >= 0)
        reporter->setRow(static_cast<size_t>(row),
                         rowState("done", file.tar().bytesWritten(),
                                  file.fileBytes(), speed[i]));
    }
  }

  for (size_t i = 0; i < targets.size(); i++) {
    const OutputFile &file = *targets[i]->file;
    const uint64_t before = file.tar().bytesWritten();
    reporter->line(NORMAL,
                   "Wrote " + created[first + i] + " (" +
                       formatBytes(file.fileBytes()) + ", " +
                       std::to_string(file.tar().entryCount()) + " entries" +
                       (speed[i] > 0 ? ", " + formatBytes(static_cast<uint64_t>(
                                                  speed[i])) + "/s"
                                     : std::string()) +
                       ")");
    char ratio[32];
    snprintf(ratio, sizeof(ratio), "%.1f%%",
             before == 0 ? 0.0 : 100.0 * file.fileBytes() / before);
    reporter->line(VERBOSE,
                   "  " + targets[i]->plan->fileName + ": " +
                       formatBytes(before) + " of tar data, compressed to " +
                       formatBytes(file.fileBytes()) + " (" + ratio + ")");
  }

  return true;
}

} // namespace extract
