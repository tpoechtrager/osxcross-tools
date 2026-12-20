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

#include "common/formats/archive/chunks.h"

#include "common/tests/harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Collects what the pipeline delivers.
class Collector : public archive::ChunkConsumer {
public:
  Collector() : failAt(SIZE_MAX), calls(0) {}

  bool beginRun(size_t run, std::string &) override {
    events.push_back("begin " + std::to_string(run));
    return true;
  }

  bool chunk(size_t run, size_t index, const std::vector<uint8_t> &data,
             std::string &error) override {
    events.push_back("chunk " + std::to_string(run) + "/" +
                     std::to_string(index));
    pieces.push_back(data);

    if (calls++ == failAt) {
      error = "the consumer failed";
      return false;
    }

    return true;
  }

  bool endRun(size_t run, std::string &) override {
    events.push_back("end " + std::to_string(run));
    return true;
  }

  std::vector<std::string> events;
  std::vector<Bytes> pieces;
  size_t failAt;
  size_t calls;
};

struct Stream {
  Bytes input;
  Bytes payload;
  std::vector<archive::PbzxChunk> chunks;
};

Stream load(const std::string &name) {
  Stream stream;

  for (const harness::Case &entry : harness::loadCases("pbzx")) {
    if (entry.name != name)
      continue;

    stream.input = entry.input;
    stream.payload =
        harness::loadFile(ut::dataDir() + "/pbzx/" + name + ".data");
  }

  REQUIRE(!stream.input.empty());
  archive::MemorySource source(stream.input);
  std::string error;
  REQUIRE(archive::listPbzxChunks(source, stream.chunks, error));
  return stream;
}

} // unnamed namespace

TEST("chunks come out in order with any number of threads") {
  Stream stream = load("tiny-chunks");
  CHECK(stream.chunks.size() > 500);

  for (unsigned threads : {1u, 2u, 3u, 8u, 33u}) {
    ut::Context context(std::to_string(threads) + " threads");
    archive::MemorySource source(stream.input);
    Collector collector;
    archive::ChunkStats stats;
    std::string error;
    std::vector<archive::ChunkRun> runs;
    runs.push_back(archive::ChunkRun(0, stream.chunks.size() - 1));
    REQUIRE(archive::decodeChunks(source, stream.chunks, runs, threads,
                                  collector, stats, error));

    Bytes all;

    for (const Bytes &piece : collector.pieces)
      all.insert(all.end(), piece.begin(), piece.end());

    CHECK(all == stream.payload);
    CHECK_EQ(stats.chunks, stream.chunks.size());
    CHECK_EQ(stats.decodedBytes, stream.payload.size());
    CHECK_EQ(collector.events.front(), "begin 0");
    CHECK_EQ(collector.events.back(), "end 0");
    CHECK_EQ(collector.events.size(), stream.chunks.size() + 2);
  }
}

TEST("a worker reads only the stored bytes of a shorter last chunk") {
  const Bytes bytes = {1, 2, 3, 4, 5};
  archive::MemorySource source(bytes);
  std::vector<archive::PbzxChunk> chunks(2);
  chunks[0].raw = chunks[1].raw = true;
  chunks[0].size = chunks[0].storedSize = 4;
  chunks[1].offset = chunks[1].start = 4;
  chunks[1].size = chunks[1].storedSize = 1;
  Collector collector;
  archive::ChunkStats stats;
  std::string error;
  std::vector<archive::ChunkRun> runs(1, archive::ChunkRun(0, 1));
  REQUIRE(
      archive::decodeChunks(source, chunks, runs, 1, collector, stats, error));
  REQUIRE(collector.pieces.size() == 2);
  CHECK(collector.pieces[1] == Bytes(1, 5));
  CHECK_EQ(stats.storedBytes, bytes.size());
}

TEST("runs of chunks are delivered one after the other") {
  Stream stream = load("text");
  REQUIRE(stream.chunks.size() == 5);
  archive::MemorySource source(stream.input);
  Collector collector;
  archive::ChunkStats stats;
  std::string error;
  std::vector<archive::ChunkRun> runs;
  runs.push_back(archive::ChunkRun(1, 2));
  runs.push_back(archive::ChunkRun(4, 4));
  runs.push_back(archive::ChunkRun(0, 0));
  REQUIRE(archive::decodeChunks(source, stream.chunks, runs, 4, collector,
                                stats, error));

  const char *want[] = {"begin 0",   "chunk 0/0", "chunk 0/1", "end 0",
                        "begin 1",   "chunk 1/0", "end 1",     "begin 2",
                        "chunk 2/0", "end 2"};
  REQUIRE(collector.events.size() == 10);

  for (size_t i = 0; i < 10; i++)
    CHECK_EQ(collector.events[i], want[i]);

  CHECK_EQ(stats.chunks, 4u);
  // The data of the chunks of the runs, in this order.
  Bytes expected;

  for (size_t index : {1, 2, 4, 0}) {
    const archive::PbzxChunk &chunk = stream.chunks[index];
    expected.insert(
        expected.end(), stream.payload.begin() + static_cast<long>(chunk.start),
        stream.payload.begin() + static_cast<long>(chunk.start + chunk.size));
  }

  Bytes got;

  for (const Bytes &piece : collector.pieces)
    got.insert(got.end(), piece.begin(), piece.end());

  CHECK(got == expected);
}

TEST("no runs, and runs that are not inside the list") {
  Stream stream = load("text");
  archive::MemorySource source(stream.input);
  Collector collector;
  archive::ChunkStats stats;
  std::string error;
  CHECK(archive::decodeChunks(source, stream.chunks,
                              std::vector<archive::ChunkRun>(), 2, collector,
                              stats, error));
  CHECK(collector.events.empty());

  std::vector<archive::ChunkRun> runs;
  runs.push_back(archive::ChunkRun(3, 5));
  CHECK(!archive::decodeChunks(source, stream.chunks, runs, 2, collector, stats,
                               error));
  CHECK_CONTAINS(error, "range");
  runs.clear();
  runs.push_back(archive::ChunkRun(2, 1));
  CHECK(!archive::decodeChunks(source, stream.chunks, runs, 2, collector, stats,
                               error));
}

TEST("a chunk that cannot be decoded ends the run with its error") {
  Stream stream = load("corrupt-xz");
  archive::MemorySource source(stream.input);

  for (unsigned threads : {1u, 4u}) {
    Collector collector;
    archive::ChunkStats stats;
    std::string error;
    std::vector<archive::ChunkRun> runs;
    runs.push_back(archive::ChunkRun(0, stream.chunks.size() - 1));
    CHECK(!archive::decodeChunks(source, stream.chunks, runs, threads,
                                 collector, stats, error));
    CHECK(!error.empty());
    // Nothing was delivered: the first chunk is the corrupt one.
    CHECK(collector.pieces.empty());
  }
}

TEST("the consumer can stop the run") {
  Stream stream = load("tiny-chunks");
  archive::MemorySource source(stream.input);

  for (unsigned threads : {1u, 5u}) {
    Collector collector;
    collector.failAt = 10;
    archive::ChunkStats stats;
    std::string error;
    std::vector<archive::ChunkRun> runs;
    runs.push_back(archive::ChunkRun(0, stream.chunks.size() - 1));
    CHECK(!archive::decodeChunks(source, stream.chunks, runs, threads,
                                 collector, stats, error));
    CHECK_EQ(error, "the consumer failed");
    CHECK_EQ(collector.pieces.size(), 11u);
  }
}

TEST("unsupported compression is refused before reading a chunk") {
  Stream stream = load("text");
  stream.chunks[0].kind = '4';
  stream.chunks[0].raw = false;
  stream.chunks[0].offset = stream.input.size();
  archive::MemorySource source(stream.input);
  Collector collector;
  archive::ChunkStats stats;
  std::string error;
  std::vector<archive::ChunkRun> runs(1, archive::ChunkRun(0, 0));
  CHECK(!archive::decodeChunks(source, stream.chunks, runs, 2, collector, stats,
                               error));
  CHECK_CONTAINS(error, "LZ4");
  CHECK(collector.events.empty());
}

TEST("a chunk that is too large is refused before any work") {
  Stream stream = load("text");
  stream.chunks[0].size = archive::MaxChunkSize + 1;
  archive::MemorySource source(stream.input);
  Collector collector;
  archive::ChunkStats stats;
  std::string error;
  std::vector<archive::ChunkRun> runs;
  runs.push_back(archive::ChunkRun(0, 0));
  CHECK(!archive::decodeChunks(source, stream.chunks, runs, 2, collector, stats,
                               error));
  CHECK_CONTAINS(error, "too large");
  CHECK(collector.events.empty());
}

TEST("a chunk with too many stored bytes is refused before any work") {
  Stream stream = load("text");
  stream.chunks[0].storedSize = archive::MaxChunkSize + 1;
  archive::MemorySource source(stream.input);
  Collector collector;
  archive::ChunkStats stats;
  std::string error;
  std::vector<archive::ChunkRun> runs;
  runs.push_back(archive::ChunkRun(0, 0));
  CHECK(!archive::decodeChunks(source, stream.chunks, runs, 2, collector, stats,
                               error));
  CHECK_CONTAINS(error, "too large");
  CHECK(collector.events.empty());
}
