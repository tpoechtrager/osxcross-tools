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

#ifndef XC_SDK_GEN_EXTRACT_PUMP_H
#define XC_SDK_GEN_EXTRACT_PUMP_H

// Writing the tarballs of a plan from the entries of a walk: the files of a
// disk image (dmg.cpp) or of a directory tree (installed.cpp), as opposed to
// the chunks of an .xip. A producer thread walks the input and hands each
// entry that goes into a tarball to a pool, in the order of the walk. The
// pool reads the content of small files and the target of symbolic links on
// its threads; the thread that called writeWalkedTarballs() takes the entries
// back in the same order, reads the large files in pieces and gives all of it
// to the router, which writes the tar entries.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/util/ordered-pool.h"
#include "common/base/util/thread-budget.h"
#include "common/formats/archive/cpio.h"
#include "extract/extractor.h"
#include "extract/index.h"
#include "extract/plan.h"

namespace extract {

// An entry of the walk that goes into a tarball. A subclass reads the content
// from its input.
class PumpJob : public util::OrderedJob {
public:
  // 'entry' has the name (the path as an Xcode has it, see sdk/path.h), the
  // mode with the type bits, owner, time and, for a regular file, the size. It
  // is set before the job is submitted. run() sets the size of a symbolic link
  // to the length of its target.
  PumpJob(util::ThreadBudget &budget, uint64_t id);

  // Reads a symbolic link and a small file under a slot of the budget.
  void run() override;

  // The target of the symbolic link of 'entry'.
  virtual bool readLinkTarget(std::string &target, std::string &error) = 0;

  // 'size' bytes of the file of 'entry' at 'offset'. It is called by several
  // threads at the same time.
  virtual bool readFileAt(uint64_t offset, uint8_t *buffer, size_t size,
                          std::string &error) = 0;

  archive::CpioEntry entry;
  // The target of a symbolic link, or the content of a small file if 'loaded'.
  std::vector<uint8_t> data;
  bool loaded;
  bool ok;
  std::string error;

private:
  util::ThreadBudget &budget;
};

// Walks the input and submits a PumpJob to the pool for each entry that goes
// into a tarball. It returns false with a message if the walk fails, and
// stops when pool.submit() returns false (an error of the consumer).
typedef std::function<bool(util::ThreadBudget &budget,
                           util::OrderedPool &pool, std::string &error)>
    WalkFunction;

// Opens the tarballs of the plan, runs 'walk' on a thread of its own and
// writes what it submits. The paths of the files are added to 'created', also
// if it fails. 'files' and 'bytes' count the entries and the file data that
// were written.
bool writeWalkedTarballs(const Index &index, const Plan &plan,
                         const ExtractOptions &options,
                         const WalkFunction &walk,
                         std::vector<std::string> &created, uint64_t &files,
                         uint64_t &bytes, std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_PUMP_H
