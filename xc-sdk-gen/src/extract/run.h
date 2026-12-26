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

#ifndef XC_SDK_GEN_EXTRACT_RUN_H
#define XC_SDK_GEN_EXTRACT_RUN_H

// What is done for one .xip: open it, check it, make the index, plan the
// tarballs and write them (or list the SDKs).

#include <iosfwd>
#include <string>
#include <vector>

#include "extract/extractor.h"
#include "extract/report.h"

namespace extract {

struct RunOptions {
  RunOptions()
      : list(false), force(false), verify(true), verifySignature(false),
        jobsAuto(false), verbosity(NORMAL) {}

  ExtractOptions extract;
  std::vector<std::string> platforms; // directory names ("MacOSX")
  // Those of them that were asked for by name, not only with "all". Unless
  // listing, an input without an SDK of one of them is an error.
  std::vector<std::string> namedPlatforms;
  bool list;
  bool force;
  // Check the SHA-1 of the input (--no-verify turns it off).
  bool verify;
  // Check the Apple signature before writing and each AEA segment on read.
  bool verifySignature;
  // -j was not given: extract.jobs is the number of processors, and is lowered
  // if the memory would not be enough (extract/threads.h).
  bool jobsAuto;
  Verbosity verbosity;
};

// Processes one input. The listing goes to 'out', progress and warnings to
// 'report'. If it fails, the tarballs that were started are deleted, and the
// reason is in 'error'.
bool processInput(const std::string &path, const RunOptions &options,
                  std::ostream &out, Reporter &report, std::string &error);

// For tests of an interrupted run: 'hook' is called when the tarballs of an
// .xip are written and the SHA-1 of the Content is still to be waited for
// (-j 2 or more). nullptr removes it. Not thread safe.
void setChecksumHookForTesting(void (*hook)());

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_RUN_H
