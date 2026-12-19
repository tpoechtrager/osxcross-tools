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

#include "common/formats/archive/chunks.h"
#include "extract/entry-reader.h"
#include "extract/index.h"
#include "extract/plan.h"
#include "extract/report.h"

namespace extract {

enum OutputFormat { FORMAT_XZ, FORMAT_GZ };

struct ExtractOptions {
  ExtractOptions()
      : jobs(1), level(5), reproducible(false), fullScan(false),
        hasSourceDateEpoch(false), sourceDateEpoch(0), hashing(false),
        reporter(nullptr), decoder(nullptr), mapper(nullptr),
        appleArchive(false),
        entryTime(0), verifySegments(true), fullIndex(false),
        format(FORMAT_XZ) {}

  std::string outputDir;
  unsigned jobs;
  int level; // of the format: 0 to 9 for xz, 1 to 12 for gzip
  bool reproducible;
  bool fullScan;
  bool hasSourceDateEpoch;
  int64_t sourceDateEpoch;
  // Another thread checks the SHA-1 meanwhile, and is one of the 'jobs'.
  bool hashing;
  // Where progress and the lines about the tarballs go; may be null.
  Reporter *reporter;
  // The input is an Apple Archive (the segments of an .aea file, decoded by
  // 'decoder') and not a cpio archive in pbzx chunks. It has no times: the
  // entries get 'entryTime'.
  const archive::ChunkDecoder *decoder;
  // Changes the entries of the cpio archive before they are routed (the
  // Command Line Tools); null for none.
  const EntryMapper *mapper;
  bool appleArchive;
  int64_t entryTime;
  // For an .aea file: the SHA-256 of every segment that is decoded is
  // checked, and the index pass reads all segments instead of searching the
  // records, which are sorted by path.
  bool verifySegments;
  bool fullIndex;
  // The compression of the tarballs: xz (levels 0 to 9) or gzip (1 to 12).
  OutputFormat format;
};

// The time of all entries of a reproducible tarball if SOURCE_DATE_EPOCH is
// not set: 2000-01-01 00:00:00 UTC.
const int64_t ReproducibleTime = 946684800;

// Writes the tarballs of the plan into options.outputDir. 'created' receives
// the paths of the files that were opened, also after an error, so that the
// caller can delete them.
bool extractSdks(const archive::Source &content, const Index &index,
                 const Plan &plan, const ExtractOptions &options,
                 archive::ChunkStats &stats, std::vector<std::string> &created,
                 std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_EXTRACTOR_H
