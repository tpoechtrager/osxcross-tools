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

#ifndef XC_SDK_GEN_EXTRACT_EXTRACTOR_H
#define XC_SDK_GEN_EXTRACT_EXTRACTOR_H

// The second pass over the Content of an .xip: the chunks that have entries
// of the SDKs that are made are decoded (all of them with fullScan), the
// cpio entries are routed to the tarballs, cut into xz blocks and compressed.
// One pass writes all tarballs; the decoders and the encoders of all
// tarballs share the threads of -j.

#include <cstdint>
#include <string>
#include <vector>

#include "extract/chunks.h"
#include "extract/index.h"
#include "extract/plan.h"
#include "extract/report.h"

namespace extract {

struct ExtractOptions {
  ExtractOptions()
      : jobs(1), level(5), reproducible(false), fullScan(false),
        hasSourceDateEpoch(false), sourceDateEpoch(0), hashing(false),
        reporter(nullptr) {}

  std::string outputDir;
  unsigned jobs;
  int level;
  bool reproducible;
  bool fullScan;
  bool hasSourceDateEpoch;
  int64_t sourceDateEpoch;
  // Another thread checks the SHA-1 meanwhile, and is one of the 'jobs'.
  bool hashing;
  // Where progress and the lines about the tarballs go; may be null.
  Reporter *reporter;
};

// The time of all entries of a reproducible tarball if SOURCE_DATE_EPOCH is
// not set: 2000-01-01 00:00:00 UTC.
const int64_t ReproducibleTime = 946684800;

// Writes the tarballs of the plan into options.outputDir. 'created' receives
// the paths of the files that were opened, also after an error, so that the
// caller can delete them.
bool extractSdks(const archive::Source &content, const Index &index,
                 const Plan &plan, const ExtractOptions &options,
                 ChunkStats &stats, std::vector<std::string> &created,
                 std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_EXTRACTOR_H
