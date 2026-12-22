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

#ifndef XC_SDK_GEN_EXTRACT_PLAN_RUN_H
#define XC_SDK_GEN_EXTRACT_PLAN_RUN_H

// What every input has in common once its index is known: plan the tarballs
// of the platforms that were asked for, show or list the SDKs, check that no
// file is overwritten by mistake, write the SDKs (how is up to the input) and
// say what was done.

#include <chrono>
#include <iosfwd>
#include <string>
#include <vector>

#include "extract/extractor.h"
#include "extract/index.h"
#include "extract/pending-files.h"
#include "extract/plan.h"
#include "extract/report.h"
#include "extract/run.h"

namespace extract {

// How the SDKs of a plan are written, which depends on the input.
class SdkWriter {
public:
  virtual ~SdkWriter() {}

  // Writes the files of the plan into options.outputDir under the temporary
  // names of 'outputs'. Every check that covers their bytes must be done
  // when it returns: then the files get their final names.
  virtual bool write(const Plan &plan, const ExtractOptions &options,
                     PendingFiles &outputs, std::string &error) = 0;

  // Called after write() succeeded, before the files get their final names:
  // says what the input needs to say.
  virtual void report(Reporter &report) = 0;
};

// Plans, lists or writes. With options.list, the SDKs go to 'out' and nothing
// is written. If writing fails, the files that were started are deleted, and
// no file gets its final name.
bool runPlan(const std::string &path, const Index &index,
             const RunOptions &options, std::ostream &out, Reporter &report,
             std::chrono::steady_clock::time_point started,
             SdkWriter &writer, std::string &error);

// The seconds since 'since'.
double secondsSince(std::chrono::steady_clock::time_point since);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_PLAN_RUN_H
