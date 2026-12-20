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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "handler/chunks.h"

#include <algorithm>
#include <chrono>

#include "common/base/platform/platform.h"

namespace handler {

namespace {

class Taker : public archive::ChunkConsumer {
public:
  explicit Taker(const std::function<bool(const std::vector<uint8_t> &,
                                          std::string &)> &take)
      : take(take), stopped(false) {}

  bool beginRun(size_t, std::string &) override { return true; }
  bool endRun(size_t, std::string &) override { return true; }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &error) override {
    if (take(data, error))
      return true;

    stopped = error.empty();
    return false;
  }

  const std::function<bool(const std::vector<uint8_t> &, std::string &)> &take;
  bool stopped;
};

} // unnamed namespace

unsigned decoderThreads(unsigned jobs) {
  if (jobs != 0)
    return jobs;

  return std::max(1u, std::min(platform::getCpuCount(), 8u));
}

bool decodeInOrder(const archive::Source &source,
                   const std::vector<archive::PbzxChunk> &chunks,
                   const archive::ChunkDecoder *decoder, unsigned jobs,
                   const std::function<bool(const std::vector<uint8_t> &,
                                            std::string &)> &take,
                   std::string &error) {
  if (chunks.empty())
    return true;

  Taker taker(take);
  archive::ChunkStats stats;
  std::vector<archive::ChunkRun> runs(1,
                                      archive::ChunkRun(0, chunks.size() - 1));
  std::string reason;

  if (archive::decodeChunks(source, chunks, runs, decoderThreads(jobs), taker,
                            stats, reason, nullptr, decoder))
    return true;

  if (taker.stopped)
    return true;

  error = reason;
  return false;
}

Status benchChunks(Context &context, const archive::Source &source,
                   const std::vector<archive::PbzxChunk> &chunks,
                   const archive::ChunkDecoder *decoder) {
  const unsigned threads = context.request.threads;
  uint64_t bytes = 0;
  uint64_t sum = 0;
  const std::chrono::steady_clock::time_point begin =
      std::chrono::steady_clock::now();

  if (!decodeInOrder(
          source, chunks, decoder, threads,
          [&](const std::vector<uint8_t> &data, std::string &) {
            for (size_t i = 0; i < data.size(); i += 64)
              sum += data[i];

            bytes += data.size();
            return true;
          },
          context.error))
    return FAILED;

  const double seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - begin)
                             .count();
  context.output.print(
      "%u threads: %.1f s, %.0f MB/s of decoded data (checksum %llu)\n",
      threads, seconds, seconds > 0 ? bytes / 1e6 / seconds : 0.0,
      io::number(sum));
  return OK;
}

} // namespace handler
