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

uint64_t sizeOf(const std::string &path) {
  platform::FileReader reader;
  return reader.open(path) ? reader.getSize() : 0;
}

// All SDKs of the application: the plan for every platform.
bool planEverything(const Index &index, Plan &everything) {
  std::vector<std::string> platforms;
  std::string ignored;

  for (const sdk::PlatformName &name : sdk::platformNames())
    platforms.push_back(name.directory);

  return makePlan(index, platforms, false, everything, ignored);
}

std::string displayName(const OutputPlan &output) {
  return output.package ? output.fileName : output.name;
}

// The names of the SDKs, one for each line, with a second column.
std::string columns(const Plan &everything,
                    const std::vector<std::string> &second) {
  size_t width = 0;

  for (const OutputPlan &output : everything.outputs)
    width = std::max(width, displayName(output).size());

  std::string text;

  for (size_t i = 0; i < everything.outputs.size(); i++) {
    const std::string name = displayName(everything.outputs[i]);
    text += "\n  " + name + std::string(width + 3 - name.size(), ' ') +
            second[i];
  }

  return text;
}

std::string plural(uint64_t count, const char *one, const char *many) {
  return std::to_string(count) + " " + (count == 1 ? one : many);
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
                           " read, " + formatSeconds(seconds(begin)));

  if (verifying)
    report.line(NORMAL, "Checksum of the Content (SHA-1): ok");

  report.line(VERBOSE, "  Hard links of the SDKs: " +
                           plural(index.linkMembers.size(), "link", "links") +
                           " to " +
                           plural(index.linkTargets.size(), "file", "files") +
                           " that have the data; the tarballs get copies");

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

  if (options.list) {
    // The listing is the output of the program.
    std::vector<std::string> option;

    for (const OutputPlan &output : plan.outputs)
      option.push_back("-p " + sdk::optionOf(output.platform));

    out << plan.app << " has " << plural(plan.outputs.size(), "SDK", "SDKs")
        << ":" << columns(plan, option) << "\n";
    return true;
  }

  // All SDKs of the application, and which of them are written.
  Plan everything;

  if (!planEverything(index, everything))
    everything = plan;

  std::vector<std::string> action;
  size_t written = 0;

  for (const OutputPlan &output : everything.outputs) {
    bool chosen = false;

    for (const OutputPlan &selected : plan.outputs)
      chosen = chosen || (selected.name == output.name &&
                          selected.fileName == output.fileName);

    action.push_back(chosen ? "write" : "skip");
    written += chosen ? 1 : 0;
  }

  report.line(NORMAL,
              "Found " + (everything.outputs.empty()
                              ? std::string("no SDKs")
                              : plural(everything.outputs.size(), "SDK",
                                       "SDKs")) +
                  " in " + plan.app + ", writing " +
                  (written == everything.outputs.size() && written != 0
                       ? std::string("all")
                       : std::to_string(written)) +
                  " to " + options.extract.outputDir +
                  (everything.outputs.empty() ? "" : ":") +
                  columns(everything, action));

  // With -p all, the block above says which SDKs there are.
  if (options.platforms.size() < sdk::platformNames().size()) {
    for (const std::string &warning : plan.warnings)
      report.line(NORMAL, "Warning: " + warning);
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

  for (const OutputPlan &output : plan.outputs) {
    const SdkDirectory &directory = index.directories[output.directory];
    report.line(VERBOSE,
                "  " + output.name + ": the directory " + directory.name +
                    " of " + output.platform + ".platform, " +
                    formatBytes(output.bytes) + " of files, libc++ headers " +
                    (output.libcxx ? "from the toolchain" : "of the SDK") +
                    (output.man ? ", with the manual pages of the toolchain"
                                : ", no manual pages"));
  }

  ChunkStats stats;
  std::vector<std::string> created;
  begin = std::chrono::steady_clock::now();
  const uint64_t readExtract = file.getBytesRead();
  ExtractOptions extractOptions = options.extract;
  extractOptions.reporter = &report;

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

  if (extractOptions.hashing)
    report.line(NORMAL, "Checksum of the Content (SHA-1): ok");

  report.line(VERBOSE,
              "  Extract pass: " + std::to_string(stats.chunks) + " of " +
                  plural(chunks.size(), "chunk", "chunks") + " decoded (" +
                  std::to_string(chunks.size() - stats.chunks) +
                  " skipped), " +
                  formatBytes(file.getBytesRead() - readExtract) + " read, " +
                  formatSeconds(seconds(begin)));
  uint64_t totalSize = 0;

  for (const std::string &name : created)
    totalSize += sizeOf(name);

  report.line(NORMAL,
              "Done: " + plural(created.size(), "tarball", "tarballs") + ", " +
                  formatBytes(totalSize) + ", in " +
                  formatSeconds(seconds(started)) + " (" +
                  plural(options.extract.jobs, "thread", "threads") + ")");
  return true;
}

} // namespace extract
