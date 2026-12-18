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

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "common/platform/platform.h"
#include "common/util/file.h"
#include "compress/gzip.h"
#include "compress/xz.h"
#include "extract/plan-run.h"
#include "extract/threads.h"

namespace extract {

TarballSet::TarballSet(const Index &index, const Plan &plan,
                       const ExtractOptions &options, BlockPool &pool)
    : options(options), pool(pool),
      targets(makeTargets(index, plan)),
      entries(new Router(targets, index, plan.app, options)),
      blockSize(options.format == FORMAT_GZ
                    ? compress::GzipBlockSize
                    : static_cast<size_t>(
                          compress::xzBlockSize(options.level))),
      shownOnce(false), progressMillis(-1) {
  std::string text;

  if (platform::getEnvironment("XC_SDK_GEN_PROGRESS_MS", text))
    progressMillis = atol(text.c_str());
}

uint64_t TarballSet::directoryMask() const {
  uint64_t mask = 0;

  for (const std::unique_ptr<Target> &target : targets)
    mask |= 1ull << target->directory;

  return mask;
}

bool TarballSet::open(std::vector<std::string> &created, std::string &error) {
  for (std::unique_ptr<Target> &target : targets) {
    target->file.reset(
        new OutputFile(pool, options.level, blockSize, options.format));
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

double secondsBetween(std::chrono::steady_clock::time_point from,
                      std::chrono::steady_clock::time_point to) {
  return std::chrono::duration<double>(to - from).count();
}

// "writing  1.20 GB -> 74.1 MB  108 MB/s  compressed 41%"
// 'encoded' is the part of 'tar' that the encoders have finished; the packed
// bytes only grow when the blocks before are written, which takes long at
// high levels.
std::string rowState(const std::string &state, uint64_t tar, uint64_t packed,
                     double perSecond, uint64_t encoded) {
  std::string tarText = formatBytes(tar);
  std::string packedText = formatBytes(packed);

  return state + std::string(state.size() < 8 ? 8 - state.size() : 0, ' ') +
         std::string(tarText.size() < 8 ? 8 - tarText.size() : 0, ' ') +
         tarText + " -> " +
         std::string(packedText.size() < 8 ? 8 - packedText.size() : 0, ' ') +
         packedText + "  " +
         (perSecond >= 1 ? formatBytes(static_cast<uint64_t>(perSecond)) + "/s"
                         : std::string("-")) +
         (state == "done" || tar == 0
              ? std::string()
              : "  compressed " +
                    std::to_string(std::min<uint64_t>(
                        100, encoded * 100 / tar)) + "%");
}

} // unnamed namespace

bool TarballSet::due() {
  Reporter *reporter = options.reporter;

  if (reporter == nullptr || !reporter->hasProgressLine())
    return false;

  const std::chrono::steady_clock::time_point now =
      std::chrono::steady_clock::now();
  const std::chrono::milliseconds wait(
      progressMillis >= 0 ? progressMillis : reporter->liveTable() ? 250 : 100);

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
                                rate.perSecond, file.inputEncoded()));
    }
  }

  const std::string compression = compressing();
  reporter->progress(compression.empty() ? total : total + ", " + compression);
}

std::string TarballSet::compressing() const {
  uint64_t sent = 0;
  uint64_t encoded = 0;
  size_t blocks = 0;

  for (const std::unique_ptr<Target> &target : targets) {
    if (target->file == nullptr)
      continue;

    sent += target->file->inputSent();
    encoded += target->file->inputEncoded();
    blocks += target->file->blocksLeft();
  }

  if (sent == 0)
    return std::string();

  return formatBytes(encoded) + " of " + formatBytes(sent) + " compressed, " +
         plural(blocks, "block", "blocks") + " running";
}

void TarballSet::describe(const ThreadBudget &budget) const {
  Reporter *reporter = options.reporter;

  if (reporter == nullptr)
    return;

  const uint64_t blockSize64 = blockSize;
  const uint64_t estimate = estimateMemory(budget.slots(), targets.size(),
                                           options.level, options.format);
  reporter->line(VERBOSE,
                 "Threads: " + std::to_string(options.jobs) +
                     " (decoding and compressing the blocks share " +
                     std::to_string(budget.slots()) + "), " +
                     (options.format == FORMAT_GZ ? "gzip" : "xz") +
                     " blocks of " + formatBinary(blockSize64) +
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
    const std::chrono::steady_clock::time_point begin =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point told = begin;

    waitWithNotice(
        *reporter, "Finishing the tarballs",
        [this]() {
          for (const std::unique_ptr<Target> &target : targets) {
            if (target->file->blocksLeft() != 0)
              return false;
          }

          return true;
        },
        nullptr,
        [&]() {
          const std::chrono::steady_clock::time_point now =
              std::chrono::steady_clock::now();
          const std::string waited = formatSeconds(secondsBetween(begin, now));

          // A terminal gets the progress line (show() adds what is
          // compressed), a log a line every 30 s.
          if (reporter->hasProgressLine()) {
            if (due())
              show("  Finishing the tarballs: " + waited);
          } else if (secondsBetween(told, now) >= 30) {
            told = now;
            reporter->line(NORMAL, "  Compressing: " + compressing() + ", " +
                                       waited);
          }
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
                                  file.fileBytes(), speed[i],
                                  file.inputEncoded()));
    }
  }

  // With a live table its rows have all these numbers; the lines then only
  // add the paths with -v.
  const bool live = reporter->liveTable();
  const Verbosity wroteLevel = live ? VERBOSE : NORMAL;

  for (size_t i = 0; i < targets.size(); i++) {
    const OutputFile &file = *targets[i]->file;
    const uint64_t before = file.tar().bytesWritten();
    reporter->line(wroteLevel,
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

  if (live)
    reporter->line(NORMAL, "Wrote to " + options.outputDir);

  return true;
}

} // namespace extract
