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
      blockSize(static_cast<size_t>(compress::xzBlockSize(options.level))) {}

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

  return true;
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
                     std::to_string(blockSize64 >> 20) +
                     " MiB, memory: about " + formatBytes(estimate) +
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

  for (size_t i = 0; i < targets.size(); i++) {
    if (!targets[i]->file->finish(error))
      return false;

    if (reporter == nullptr)
      continue;

    const OutputFile &file = *targets[i]->file;
    const uint64_t before = file.tar().bytesWritten();
    reporter->line(NORMAL, "Wrote " + created[first + i] + " (" +
                               formatBytes(file.fileBytes()) + ", " +
                               std::to_string(file.tar().entryCount()) +
                               " entries)");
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
