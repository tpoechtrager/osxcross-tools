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

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/xz.h"
#include "extract/plan-run.h"
#include "extract/threads.h"

namespace extract {

TarballSet::TarballSet(const Index &index, const Plan &plan,
                       const ExtractOptions &options, util::WorkerPool &pool)
    : options(options), pool(pool), targets(makeTargets(index, plan)),
      entries(new Router(targets, index, plan.app, options)),
      blockSize(
          options.format == FORMAT_GZ
              ? compress::GzipBlockSize
              : static_cast<size_t>(compress::xzBlockSize(options.level))),
      shownOnce(false), extractionDone(false), progressMillis(-1) {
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

bool TarballSet::open(PendingFiles &outputs, std::string &error) {
  for (std::unique_ptr<Target> &target : targets) {
    // Blocks that are sent and not written: those that run (-j), the two
    // that the pool queues, and the ones that wait for an earlier block.
    target->file.reset(new OutputFile(pool, options.level, blockSize,
                                      options.format,
                                      std::max(1u, options.jobs) * 2 + 2));
    OutputFile &file = *target->file;
    std::string partial;

    if (!outputs.create(
            target->plan->fileName,
            [&](const std::string &path) { return file.create(path, error); },
            partial, error))
      return false;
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

// "extracting     1.20 GB ->  74.1 MB  108 MB/s". The state is one of
// waiting, extracting, "compressing 41%" and done; the rate (of the tar data)
// is left out where it means nothing.
std::string rowState(const std::string &state, uint64_t tar, uint64_t packed,
                     double perSecond) {
  std::string tarText = util::formatBytes(tar);
  std::string packedText = util::formatBytes(packed);
  std::string text =
      state + std::string(state.size() < 16 ? 16 - state.size() : 0, ' ') +
      std::string(tarText.size() < 8 ? 8 - tarText.size() : 0, ' ') +
      tarText + " -> " +
      std::string(packedText.size() < 8 ? 8 - packedText.size() : 0, ' ') +
      packedText;

  if (perSecond >= 1)
    text += "  " + util::formatBytes(static_cast<uint64_t>(perSecond)) + "/s";

  return text;
}

// How much of the tar data of 'file' is compressed, in percent.
std::string percentCompressed(const OutputFile &file) {
  const uint64_t tar = file.tar().bytesWritten();
  return std::to_string(std::min<uint64_t>(
             100, tar == 0 ? 100 : file.inputEncoded() * 100 / tar)) + "%";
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
                       extractionDone
                           ? rowState("compressing " + percentCompressed(file),
                                      tar, file.fileBytes(), 0)
                           : rowState("extracting", tar, file.fileBytes(),
                                      rate.perSecond));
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

  return util::formatBytes(encoded) + " of " + util::formatBytes(sent) +
         " compressed, " + util::plural(blocks, "block", "blocks") + " running";
}

void TarballSet::describe(const util::ThreadBudget &budget) const {
  Reporter *reporter = options.reporter;

  if (reporter == nullptr)
    return;

  reporter->line(VERBOSE,
                 "  Decoding and compressing the blocks share " +
                     std::to_string(budget.slots()) + " of the threads");
}

bool TarballSet::finish(PendingFiles &outputs, std::string &error) {
  for (std::unique_ptr<Target> &target : targets) {
    if (!entries->finishTarget(*target)) {
      error = entries->message();
      return false;
    }
  }

  // All last blocks go to the pool before the first wait.
  extractionDone = true;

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

    // The rows say "compressing" from now on, also if it is quick.
    if (reporter->hasProgressLine())
      show("  Finishing the tarballs");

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
          const std::string waited =
              util::formatSeconds(secondsBetween(begin, now));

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
                                  file.fileBytes(), speed[i]));
    }
  }

  // With a live table its rows have all these numbers; the lines then only
  // add the paths with -v.
  const bool live = reporter->liveTable();
  const Verbosity wroteLevel = live ? VERBOSE : NORMAL;

  for (size_t i = 0; i < targets.size(); i++) {
    const OutputFile &file = *targets[i]->file;
    const uint64_t before = file.tar().bytesWritten();
    outputs.note(
        wroteLevel,
        "Wrote " +
            util::joinPath(options.outputDir, targets[i]->plan->fileName) +
            " (" + util::formatBytes(file.fileBytes()) + ", " +
            std::to_string(file.tar().entryCount()) + " entries" +
            (speed[i] > 0
                 ? ", " + util::formatBytes(static_cast<uint64_t>(speed[i])) +
                       "/s"
                 : std::string()) +
            ")");
    char ratio[32];
    snprintf(ratio, sizeof(ratio), "%.1f%%",
             before == 0 ? 0.0 : 100.0 * file.fileBytes() / before);
    outputs.note(VERBOSE, "  " + targets[i]->plan->fileName + ": " +
                              util::formatBytes(before) +
                              " of tar data, compressed to " +
                              util::formatBytes(file.fileBytes()) + " (" +
                              ratio + ")");
  }

  if (live)
    outputs.note(NORMAL, "Wrote to " + options.outputDir);

  return true;
}

} // namespace extract
