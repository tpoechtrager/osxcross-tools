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

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/macbinary.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "extract/aea.h"
#include "extract/clt.h"
#include "extract/dmg.h"
#include "extract/index.h"
#include "extract/installed.h"
#include "extract/plan-run.h"
#include "extract/plan.h"
#include "extract/verify.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

// Writes the SDKs from the chunks of an .xip. The SHA-1 of the Content is
// checked on a thread of its own that was started before the index pass; if it
// is still running when the second pass starts, it is one of the threads of
// -j, and what is left of it is waited for after the tarballs are written.
class XipWriter : public SdkWriter {
public:
  XipWriter(const archive::FileSource &file, const archive::Source &content,
            const Index &index, size_t chunkCount, Sha1Verifier &verifier,
            bool verifying)
      : file(file), content(content), index(index), chunkCount(chunkCount),
        verifier(verifier), verifying(verifying), stats() {}

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override {
    ExtractOptions extractOptions = options;
    began = std::chrono::steady_clock::now();
    readBefore = file.getBytesRead();
    extractOptions.hashing = verifier.running();
    const bool extracted =
        extractSdks(content, index, plan, extractOptions, stats, created,
                    error);

    if (!extracted) {
      verifier.cancel();
      return false;
    }

    if (!verifying)
      return true;

    // What is left of the checksum.
    if (options.reporter != nullptr) {
      waitWithNotice(*options.reporter,
                     "Verifying the checksum of the input",
                     [this]() { return !verifier.running(); },
                     [this]() {
                       return verifier.bytesTotal() == 0
                                  ? 1.0
                                  : static_cast<double>(verifier.bytesDone()) /
                                        static_cast<double>(
                                            verifier.bytesTotal());
                     });
    }

    return verifier.finish(error);
  }

  void report(Reporter &reporter) override {
    if (verifying)
      reporter.line(NORMAL, "Checksum of the input (SHA-1): ok");

    reporter.line(VERBOSE,
                  "  Extract pass: " + std::to_string(stats.chunks) + " of " +
                      util::plural(chunkCount, "chunk", "chunks") +
                      " decoded (" + std::to_string(chunkCount - stats.chunks) +
                      " skipped), " +
                      util::formatBytes(file.getBytesRead() - readBefore) +
                      " read, " + util::formatSeconds(secondsSince(began)));
  }

private:
  const archive::FileSource &file;
  const archive::Source &content;
  const Index &index;
  size_t chunkCount;
  Sha1Verifier &verifier;
  bool verifying;
  archive::ChunkStats stats;
  std::chrono::steady_clock::time_point began;
  uint64_t readBefore = 0;
};

bool processXip(archive::FileSource &file, const std::string &path,
                const std::string &fileName, const RunOptions &options,
                std::ostream &out, Reporter &report,
                std::chrono::steady_clock::time_point started,
                std::string &error) {
  archive::XarReader xar;

  if (!xar.open(file, error)) {
    error = path + ": " + error;
    return false;
  }

  if (options.verifySignature) {
    const int64_t now =
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count();
    archive::XarSignatureResult result;
    std::string reason;
    const archive::XarSignatureStatus status = archive::verifyXarSignature(
        xar, archive::getAppleSoftwareUpdateTrust(now), result, reason);

    if (status != archive::XAR_SIGNATURE_VALID) {
      error = path + ": " +
              (status == archive::XAR_SIGNATURE_MISSING
                   ? "not signed: "
                   : status == archive::XAR_SIGNATURE_UNTRUSTED
                         ? ""
                         : "invalid or unsupported signature: ") +
              reason;
      return false;
    }

    report.line(NORMAL, "Signature of the input: ok (\"" + result.signer +
                            "\", chain to the built-in Apple root)");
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
                          util::formatBytes(file.size()) + ")");
  report.line(VERBOSE, "  The Content of the archive is " +
                           util::formatBytes(length) + " in " +
                           util::plural(chunks.size(), "chunk", "chunks") +
                           " (pbzx)");

  // The SHA-1 of the Content is checked on a thread of its own, from the
  // start: it reads the file while the index pass does, and what is left of it
  // runs beside the second pass. It is one of the -j threads. With one thread
  // it is checked first, by itself. --no-verify leaves it out. It reads through
  // a handle of its own, so that the bytes that the passes read (progress and
  // -v) do not include its bytes.
  const bool hashing = options.verify &&
                       contentFile->archivedChecksumStyle == "sha1" &&
                       contentFile->archivedChecksum.size() == 40;

  // The signature covers Content only through this checksum.
  if (options.verifySignature && !hashing) {
    error = path + ": the signed table has no SHA-1 of the Content";
    return false;
  }
  archive::FileSource hashFile;

  if (hashing) {
    if (!hashFile.open(path, error))
      return false;

    if (hashFile.size() != file.size()) {
      error = path + ": the file changed while it was read";
      return false;
    }
  }

  // Checks the range against the size of the file, so after open().
  archive::SliceSource hashContent(hashFile, offset, length);

  Sha1Verifier verifier;
  const unsigned jobs = std::max(1u, options.extract.jobs);
  bool verifying = false;

  if (!options.verify) {
    report.line(NORMAL, "Checksum of the input: not checked (--no-verify)");
  } else if (!hashing) {
    report.line(VERBOSE,
                "  The archive has no SHA-1 of the Content to check");
  }

  if (hashing) {
    if (!verifier.start(hashContent, contentFile->archivedChecksum, error))
      return false;

    verifying = true;

    if (jobs <= 1) {
      waitWithNotice(report, "Verifying the checksum of the input",
                     [&verifier]() { return !verifier.running(); },
                     [&verifier]() {
                       return static_cast<double>(verifier.bytesDone()) /
                              static_cast<double>(verifier.bytesTotal());
                     });

      if (!verifier.finish(error)) {
        error = path + ": " + error;
        return false;
      }

      verifying = false;
      report.line(NORMAL, "Checksum of the input (SHA-1): ok");
    }
  }

  Index index;
  archive::ChunkStats indexStats;
  auto begin = std::chrono::steady_clock::now();
  const uint64_t readBefore = file.getBytesRead();
  const unsigned indexThreads =
      verifier.running() && jobs > 1 ? jobs - 1 : jobs;
  bool indexed;

  {
    PhaseNotice notice(report, "Reading the index",
                       archive::bytesReadFromNow(file), length);
    indexed = buildIndex(content, chunks, indexThreads, index, indexStats,
                         error);
  }

  if (!indexed) {
    verifier.cancel();
    error = path + ": " + error;
    return false;
  }

  // Listing needs no second pass: the checksum is finished here.
  if (verifying && options.list) {
    waitWithNotice(report, "Verifying the checksum of the input",
                   [&verifier]() { return !verifier.running(); },
                   [&verifier]() {
                     return static_cast<double>(verifier.bytesDone()) /
                            static_cast<double>(verifier.bytesTotal());
                   });

    if (!verifier.finish(error)) {
      error = path + ": " + error;
      return false;
    }

    verifying = false;
    report.line(NORMAL, "Checksum of the input (SHA-1): ok");
  }

  report.line(VERBOSE,
              std::string("  Entries are ") +
                  (index.sortedByName ? "directories first, then sorted by "
                                        "name (Xcode 13 and later)"
                                      : "in the order of a tree (Xcode 12 "
                                        "and earlier)"));
  report.line(
      VERBOSE,
      "  Index pass: " + util::plural(indexStats.chunks, "chunk", "chunks") +
          " decoded, " + util::formatBytes(file.getBytesRead() - readBefore) +
          " read, " + util::formatSeconds(secondsSince(begin)));

  report.line(VERBOSE,
              "  Hard links of the SDKs: " +
                  util::plural(index.linkMembers.size(), "link", "links") +
                  " to " +
                  util::plural(index.linkTargets.size(), "file", "files") +
                  " that have the data; the tarballs get copies");

  XipWriter writer(file, content, index, chunks.size(), verifier, verifying);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // unnamed namespace

bool processInput(const std::string &path, const RunOptions &options,
                  std::ostream &out, Reporter &report, std::string &error) {
  const std::chrono::steady_clock::time_point started =
      std::chrono::steady_clock::now();
  const std::string fileName = displayBaseName(path);
  if (options.verifySignature && util::isDirectory(path)) {
    error = path + ": --verify-signature supports only .xip files";
    return false;
  }

  // An installed Xcode or the Command Line Tools.
  if (util::isDirectory(path))
    return processInstalled(path, options, out, report, started, error);

  archive::FileSource file;

  if (!file.open(path, error))
    return false;

  // An old download of a disk image is a MacBinary file: the image is its
  // data fork. From here on the file is that fork.
  uint64_t forkOffset = 0, forkLength = 0;

  if (archive::findMacBinaryDataFork(file, forkOffset, forkLength)) {
    if (!file.setWindow(forkOffset, forkLength, error)) {
      error = path + ": " + error;
      return false;
    }

    report.line(VERBOSE, "  MacBinary file: the data fork of " +
                             util::formatBytes(forkLength) + " is read");
  }

  if (options.verifySignature &&
      (forkLength != 0 || isAeaFile(file) || isDiskImage(file))) {
    error = path + ": --verify-signature supports only .xip files";
    return false;
  }

  if (isAeaFile(file))
    return processAea(file, path, fileName, options, out, report, started,
                      error);

  // The kind of the input is in its bytes, not in the name of the file: an
  // .xip is a XAR archive, a .dmg has a trailer of the UDIF format.
  if (isDiskImage(file) && isCommandLineToolsImage(file))
    return processCommandLineTools(file, path, fileName, options, out, report,
                                   started, error);

  if (isDiskImage(file))
    return processDiskImage(file, path, fileName, options, out, report,
                            started, error);

  return processXip(file, path, fileName, options, out, report, started,
                    error);
}

} // namespace extract
