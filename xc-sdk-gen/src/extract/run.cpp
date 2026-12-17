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

#include "archive/pbzx.h"
#include "archive/xar.h"
#include "common/util/file.h"
#include "extract/file-source.h"
#include "extract/index.h"
#include "extract/plan.h"
#include "extract/verify.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

double seconds(std::chrono::steady_clock::time_point since) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                       since).count();
}

} // unnamed namespace

bool processInput(const std::string &path, const RunOptions &options,
                  std::ostream &out, std::ostream &log, std::string &error) {
  FileSource file;

  if (!file.open(path, error))
    return false;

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

  if (options.verbose)
    log << path << ": " << chunks.size() << " chunks, " << length
        << " bytes\n";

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
  } else if (!hashing && options.verbose) {
    log << path << ": the archive has no SHA-1 of the Content to check\n";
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

  if (options.verbose)
    log << path << ": entries: "
        << (index.sortedByName ? "directories first, then sorted by name"
                               : "in the order of a tree")
        << "\n"
        << path << ": index pass: " << indexStats.chunks << " chunks decoded, "
        << (file.getBytesRead() - readBefore) << " bytes read, "
        << seconds(begin) << " s" << (verifying ? ", SHA-1 verified" : "")
        << "\n";

  Plan plan;
  std::vector<std::string> platforms = options.platforms;

  if (options.list) {
    platforms.clear();

    for (const sdk::PlatformName &name : sdk::platformNames())
      platforms.push_back(name.directory);
  }

  if (!makePlan(index, platforms, !options.list, plan, error)) {
    error = path + ": " + error;
    return false;
  }

  for (const std::string &warning : plan.warnings) {
    if (!options.list)
      log << "xc-sdk-gen: " << path << ": warning: " << warning << "\n";
  }

  if (options.list) {
    for (const OutputPlan &output : plan.outputs)
      out << sdk::optionOf(output.platform) << "\t" << output.name << "\t"
          << output.fileName << "\n";

    return true;
  }

  if (!options.force) {
    for (const OutputPlan &output : plan.outputs) {
      const std::string target =
          util::joinPath(options.extract.outputDir, output.fileName);

      if (util::pathExists(target)) {
        error = target + " exists (use -f to overwrite it)";
        return false;
      }
    }
  }

  ChunkStats stats;
  std::vector<std::string> created;
  begin = std::chrono::steady_clock::now();
  const uint64_t readExtract = file.getBytesRead();
  ExtractOptions extractOptions = options.extract;

  if (hashing && !early) {
    if (!verifier.start(content, contentFile->archivedChecksum, error))
      return false;

    extractOptions.hashing = true;
  }

  bool extracted = extractSdks(content, index, plan, extractOptions, stats,
                               created, error);

  if (!extracted)
    verifier.cancel();

  // A damaged .xip may still give tarballs: they are deleted.
  if (extracted && extractOptions.hashing && !verifier.finish(error))
    extracted = false;

  if (!extracted) {
    for (const std::string &createdPath : created)
      util::removeTree(createdPath);

    error = path + ": " + error;
    return false;
  }

  if (options.verbose && extractOptions.hashing)
    log << path << ": SHA-1 verified\n";

  if (options.verbose) {
    log << path << ": extract pass: " << stats.chunks << " of "
        << chunks.size() << " chunks decoded, "
        << (file.getBytesRead() - readExtract) << " bytes read, "
        << seconds(begin) << " s\n";

    for (const std::string &name : created)
      log << path << ": wrote " << name << "\n";
  }

  return true;
}

} // namespace extract
