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

#include "extract/run.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <set>

#include "archive/pbzx.h"
#include "archive/xar.h"
#include "common/platform/platform.h"
#include "common/util/file.h"
#include "extract/dmg.h"
#include "extract/file-source.h"
#include "extract/index.h"
#include "extract/plan-run.h"
#include "extract/plan.h"
#include "extract/verify.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

// Writes the SDKs from the chunks of an .xip, and checks its SHA-1 beside the
// second pass (or before it, if there are fewer than three threads).
class XipWriter : public SdkWriter {
public:
  XipWriter(const FileSource &file, const archive::Source &content,
            const Index &index, size_t chunkCount, Sha1Verifier &verifier,
            bool hashing, bool early)
      : file(file), content(content), index(index), chunkCount(chunkCount),
        verifier(verifier), hashing(hashing), early(early), checksum(false),
        stats() {}

  void setChecksum(const std::string &value) { archived = value; }

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override {
    ExtractOptions extractOptions = options;
    began = std::chrono::steady_clock::now();
    readBefore = file.getBytesRead();

    if (hashing && !early) {
      if (!verifier.start(content, archived, error))
        return false;

      extractOptions.hashing = true;
    }

    checksum = extractOptions.hashing;
    bool extracted =
        extractSdks(content, index, plan, extractOptions, stats, created,
                    error);

    if (!extracted)
      verifier.cancel();

    return extracted && (!checksum || verifier.finish(error));
  }

  void report(Reporter &reporter) override {
    if (checksum)
      reporter.line(NORMAL, "Checksum of the Content (SHA-1): ok");

    reporter.line(VERBOSE,
                  "  Extract pass: " + std::to_string(stats.chunks) + " of " +
                      plural(chunkCount, "chunk", "chunks") + " decoded (" +
                      std::to_string(chunkCount - stats.chunks) +
                      " skipped), " +
                      formatBytes(file.getBytesRead() - readBefore) +
                      " read, " + formatSeconds(secondsSince(began)));
  }

private:
  const FileSource &file;
  const archive::Source &content;
  const Index &index;
  size_t chunkCount;
  Sha1Verifier &verifier;
  bool hashing;
  bool early;
  bool checksum;
  std::string archived;
  ChunkStats stats;
  std::chrono::steady_clock::time_point began;
  uint64_t readBefore = 0;
};

bool processXip(FileSource &file, const std::string &path,
                const std::string &fileName, const RunOptions &options,
                std::ostream &out, Reporter &report,
                std::chrono::steady_clock::time_point started,
                std::string &error) {
  archive::XarReader xar;

  if (!xar.open(file, error)) {
    error = path + ": " + error;
    return false;
  }

  const archive::XarFile *contentFile = xar.find("Content");

  if (contentFile == nullptr || !contentFile->hasData) {
    error = path + ": this is not an Xcode .xip (no Content)";
    return false;
  }

  if (contentFile->encoding != archive::XarFile::STORED) {
    error = path + ": the Content of the XAR archive is encoded";
    return false;
  }

  uint64_t offset, length;

  if (!xar.dataRange(*contentFile, offset, length, error)) {
    error = path + ": " + error;
    return false;
  }

  archive::SliceSource content(file, offset, length);
  std::vector<archive::PbzxChunk> chunks;

  if (!archive::listPbzxChunks(content, chunks, error)) {
    error = path + ": " + error;
    return false;
  }

  report.line(NORMAL, "Reading " + fileName + " (" +
                          formatBytes(file.size()) + ")");
  report.line(VERBOSE, "  The Content of the archive is " +
                           formatBytes(length) + " in " +
                           plural(chunks.size(), "chunk", "chunks") +
                           " (pbzx)");

  // The SHA-1 of the Content: checked on a thread of its own, beside the
  // decoders of the index pass if only the SDKs are listed, and else beside
  // the second pass, in which the encoders are the slow part. With fewer than
  // three threads it is checked first, by itself.
  Sha1Verifier verifier;
  const bool hashing = contentFile->archivedChecksumStyle == "sha1" &&
                       contentFile->archivedChecksum.size() == 40;
  const unsigned jobs = std::max(1u, options.extract.jobs);
  const bool early = hashing && (options.list || jobs < 3);
  bool verifying = false;

  if (early) {
    if (!verifier.start(content, contentFile->archivedChecksum, error))
      return false;

    verifying = true;

    if (jobs <= 1 && !verifier.finish(error)) {
      error = path + ": " + error;
      return false;
    }
  } else if (!hashing) {
    report.line(VERBOSE,
                "  The archive has no SHA-1 of the Content to check");
  }

  Index index;
  ChunkStats indexStats;
  auto begin = std::chrono::steady_clock::now();
  const uint64_t readBefore = file.getBytesRead();
  const unsigned indexThreads = verifying && jobs > 1 ? jobs - 1 : jobs;
  bool indexed = buildIndex(content, chunks, indexThreads, index, indexStats,
                            error);

  if (!indexed) {
    verifier.cancel();
    error = path + ": " + error;
    return false;
  }

  if (verifying && jobs > 1 && !verifier.finish(error)) {
    error = path + ": " + error;
    return false;
  }

  report.line(VERBOSE,
              std::string("  Entries are ") +
                  (index.sortedByName ? "directories first, then sorted by "
                                        "name (Xcode 13 and later)"
                                      : "in the order of a tree (Xcode 12 "
                                        "and earlier)"));
  report.line(VERBOSE, "  Index pass: " + plural(indexStats.chunks, "chunk",
                                                  "chunks") +
                           " decoded, " +
                           formatBytes(file.getBytesRead() - readBefore) +
                           " read, " + formatSeconds(secondsSince(begin)));

  if (verifying)
    report.line(NORMAL, "Checksum of the Content (SHA-1): ok");

  report.line(VERBOSE, "  Hard links of the SDKs: " +
                           plural(index.linkMembers.size(), "link", "links") +
                           " to " +
                           plural(index.linkTargets.size(), "file", "files") +
                           " that have the data; the tarballs get copies");

  XipWriter writer(file, content, index, chunks.size(), verifier, hashing,
                   early);
  writer.setChecksum(contentFile->archivedChecksum);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // unnamed namespace

bool processInput(const std::string &path, const RunOptions &options,
                  std::ostream &out, Reporter &report, std::string &error) {
  const std::chrono::steady_clock::time_point started =
      std::chrono::steady_clock::now();
  const std::string fileName = baseName(path);
  FileSource file;

  if (!file.open(path, error))
    return false;

  // The kind of the input is in its bytes, not in the name of the file: an
  // .xip is a XAR archive, a .dmg has a trailer of the UDIF format.
  if (isDiskImage(file))
    return processDiskImage(file, path, fileName, options, out, report,
                            started, error);

  return processXip(file, path, fileName, options, out, report, started,
                    error);
}

} // namespace extract
