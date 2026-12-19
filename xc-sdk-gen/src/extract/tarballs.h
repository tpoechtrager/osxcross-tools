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

#ifndef XC_SDK_GEN_EXTRACT_TARBALLS_H
#define XC_SDK_GEN_EXTRACT_TARBALLS_H

// The tarballs of a plan while they are written: the files, the router that
// sends the entries to them, and the end of each archive. The source of the
// entries (the chunks of an .xip, the files of a disk image) is not its
// business: it feeds the router() with the events of a cpio reader.

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "common/base/util/thread-budget.h"
#include "common/base/util/worker-pool.h"
#include "extract/extractor.h"
#include "extract/router.h"

namespace extract {

class TarballSet {
public:
  // 'index', 'plan', 'options' and 'pool' must outlive the object.
  TarballSet(const Index &index, const Plan &plan,
             const ExtractOptions &options, util::WorkerPool &pool);

  TarballSet(const TarballSet &) = delete;
  TarballSet &operator=(const TarballSet &) = delete;

  // Creates the files and adds their paths to 'created' (also the ones that
  // were made before an error, so that the caller can delete them).
  bool open(std::vector<std::string> &created, std::string &error);

  Router &router() { return *entries; }
  size_t size() const { return targets.size(); }

  // The bit of each SDK directory of the plan, as in Index::masks.
  uint64_t directoryMask() const;

  // Says with -v how many threads and how much memory there are.
  void describe(const util::ThreadBudget &budget) const;

  // True if the progress should be shown again now: the first time, then at
  // most four times a second with a table, ten times a second with a line.
  bool due();

  // Shows the progress: 'total' is the progress line, and the rows of the
  // table (the state, the tar data and the compressed bytes so far and the
  // speed of each tarball) are updated if there is a table.
  void show(const std::string &total);

  // Adds what the toolchain gives, ends the archives, waits for the blocks
  // and closes the files; says what was written (the paths are those that
  // open() added to 'created' at 'first').
  bool finish(const std::vector<std::string> &created, size_t first,
              std::string &error);

private:
  // "1.2 GB of 3.4 GB compressed, 24 blocks running": the input of all
  // tarballs that the encoders have finished, and the input that was sent to
  // them. Empty before the first block was sent.
  std::string compressing() const;

  const ExtractOptions &options;
  util::WorkerPool &pool;
  std::vector<std::unique_ptr<Target> > targets;
  std::unique_ptr<Router> entries;
  size_t blockSize;

  // The speed of a tarball over the last second or so.
  struct Rate {
    Rate() : bytes(0), perSecond(0) {}

    std::chrono::steady_clock::time_point time;
    uint64_t bytes;
    double perSecond;
  };

  std::vector<Rate> rates;
  std::chrono::steady_clock::time_point lastShown;
  bool shownOnce;
  bool extractionDone; // the rows say "compressing" and not "extracting"
  // The pause between two shows; -1 for the default (250 ms with a table,
  // 100 ms with a line). XC_SDK_GEN_PROGRESS_MS sets it, for the tests: the
  // fixtures are done before the first pause is over.
  long progressMillis;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_TARBALLS_H
