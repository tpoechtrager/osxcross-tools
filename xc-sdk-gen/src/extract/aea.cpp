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

#include "extract/aea.h"

#include <chrono>
#include <ctime>
#include <cstring>

#include "common/base/util/format.h"
#include "common/formats/archive/aea.h"
#include "extract/aea-index.h"
#include "extract/plan-run.h"

namespace extract {

namespace {

// Decodes a segment, and checks its SHA-256 unless it is switched off.
class AeaDecoder : public archive::ChunkDecoder {
public:
  AeaDecoder(const std::vector<archive::AeaSegment> &segments,
             uint32_t segmentSize, bool verify)
      : segments(segments), segmentSize(segmentSize), verify(verify) {}

  bool decode(const archive::PbzxChunk &chunk, const uint8_t *stored,
              uint8_t *out, std::string &error) const override {
    const uint64_t index = chunk.start / segmentSize;

    if (index >= segments.size() || segments[index].start != chunk.start) {
      error = "a segment of the AEA file is not where its table says";
      return false;
    }

    return archive::decodeAeaSegment(segments[index], stored, out, verify,
                                     error);
  }

private:
  const std::vector<archive::AeaSegment> &segments;
  uint32_t segmentSize;
  bool verify;
};

class AeaWriter : public SdkWriter {
public:
  AeaWriter(const archive::FileSource &file, const Index &index,
            size_t segmentCount, const archive::ChunkDecoder &decoder,
            int64_t time, bool verify)
      : file(file), index(index), segmentCount(segmentCount), decoder(decoder),
        time(time), verify(verify), stats(), readBefore(0) {}

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override {
    ExtractOptions extractOptions = options;
    extractOptions.decoder = &decoder;
    extractOptions.appleArchive = true;
    extractOptions.entryTime = time;
    began = std::chrono::steady_clock::now();
    readBefore = file.getBytesRead();
    return extractSdks(file, index, plan, extractOptions, stats, created,
                       error);
  }

  void report(Reporter &reporter) override {
    reporter.line(
        VERBOSE,
        "  Extract pass: " + std::to_string(stats.chunks) + " of " +
            util::plural(segmentCount, "segment", "segments") + " decoded (" +
            std::to_string(segmentCount - stats.chunks) + " skipped), " +
            util::formatBytes(file.getBytesRead() - readBefore) + " read, " +
            util::formatSeconds(secondsSince(began)) +
            (verify ? ", SHA-256 of each checked" : ""));
  }

private:
  const archive::FileSource &file;
  const Index &index;
  size_t segmentCount;
  const archive::ChunkDecoder &decoder;
  int64_t time;
  bool verify;
  archive::ChunkStats stats;
  std::chrono::steady_clock::time_point began;
  uint64_t readBefore;
};

} // unnamed namespace

bool isAeaFile(const archive::Source &file) {
  uint8_t magic[4];
  std::string ignored;

  return file.size() >= 4 && file.read(0, magic, 4, ignored) &&
         memcmp(magic, "AEA1", 4) == 0;
}

bool processAea(const archive::FileSource &file, const std::string &path,
                const std::string &fileName, const RunOptions &options,
                std::ostream &out, Reporter &report,
                std::chrono::steady_clock::time_point started,
                std::string &error) {
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;
  report.line(NORMAL, "Reading " + fileName + " (" +
                          util::formatBytes(file.size()) + ")");
  bool listed;
  std::string signature;

  {
    PhaseNotice notice(report, "Reading the segment tables",
                       archive::bytesReadFromNow(file), file.size());
    listed = archive::listAeaSegments(
        file, info, segments, error,
        options.verifySignature ? &signature : nullptr);
  }

  if (!listed) {
    error = path + ": " + error;
    return false;
  }

  if (options.verifySignature)
    report.line(NORMAL, signature);

  // The Apple Archive has no times. The entries get the time of this run,
  // taken once, as extracting the archive would give them.
  const int64_t time = static_cast<int64_t>(::time(nullptr));
  std::vector<archive::PbzxChunk> chunks;

  for (const archive::AeaSegment &segment : segments) {
    archive::PbzxChunk chunk;
    chunk.offset = segment.offset;
    chunk.storedSize = segment.storedSize;
    chunk.size = segment.size;
    chunk.start = segment.start;
    chunk.raw = segment.raw;
    chunk.kind = static_cast<char>(segment.compression);
    chunks.push_back(chunk);
  }

  const bool verify = options.extract.verifySegments;
  AeaDecoder decoder(segments, info.segmentSize, verify);
  report.line(VERBOSE,
              "  The payload is " + util::formatBytes(info.payloadSize) +
                  " in " +
                  util::plural(segments.size(), "segment", "segments") +
                  " (AEA, Apple Archive)");

  if (!verify)
    report.line(NORMAL, "Checksum of the input: not checked (--no-verify)");

  const unsigned jobs = std::max(1u, options.extract.jobs);
  Index index;
  AeaIndexStats indexStats;
  auto begin = std::chrono::steady_clock::now();
  const uint64_t readBefore = file.getBytesRead();
  bool indexed = false;
  bool sorted = false;
  std::unique_ptr<PhaseNotice> notice(
      new PhaseNotice(report, "Reading the index",
                      archive::bytesReadFromNow(file), file.size()));

  if (!options.extract.fullIndex) {
    std::string reason;
    AeaIndexResult result = buildAeaIndexSorted(
        file, chunks, decoder, jobs, time, index, indexStats, reason, error,
        verify);

    if (result == AEA_INDEX_FAILED) {
      error = path + ": " + error;
      return false;
    }

    sorted = result == AEA_INDEX_OK;
    indexed = sorted;
    notice->end();

    if (!sorted)
      report.line(VERBOSE, "  The records cannot be searched by their paths "
                           "(" + reason + "): reading all segments");
  }

  if (!indexed) {
    indexStats = AeaIndexStats();
    begin = std::chrono::steady_clock::now();
    notice.reset(new PhaseNotice(report, "Reading all segments",
                                 archive::bytesReadFromNow(file), file.size()));

    if (!buildAeaIndexFull(file, chunks, decoder, jobs, time, index,
                           indexStats, error)) {
      error = path + ": " + error;
      return false;
    }
  }

  notice->end();
  report.line(
      VERBOSE,
      std::string("  Index pass (") +
          (sorted ? "records sorted by path, searched"
                  : "all "
                    "segments") +
          "): " + util::plural(indexStats.probed, "segment", "segments") +
          " looked at, " +
          util::plural(indexStats.parsed, "segment", "segments") + " read, " +
          util::formatBytes(file.getBytesRead() - readBefore) +
          " read from the file, " + util::formatSeconds(secondsSince(begin)));

  if (verify)
    report.line(NORMAL, std::string("Checksums of the segments (SHA-256) "
                                    "that were read: ok"));

  AeaWriter writer(file, index, chunks.size(), decoder, time, verify);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // namespace extract
