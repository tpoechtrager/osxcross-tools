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

#include "extract/output.h"

#include <algorithm>
#include <atomic>
#include <memory>

#include "common/util/file.h"
#include "common/formats/compress/xz.h"
#include "extract/block-pool.h"
#include "extract/thread-budget.h"
#include "common/tests/harness/python.h"
#include "common/tests/harness/sinks.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// One file entry with data of an unpredictable but fixed content.
struct Piece {
  std::string path;
  size_t size;
  unsigned seed;
};

Bytes content(const Piece &piece) {
  Bytes data(piece.size);
  uint32_t state = piece.seed * 2654435761u + 1;

  for (size_t i = 0; i < data.size(); i++) {
    state = state * 1103515245u + 12345u;
    data[i] = static_cast<uint8_t>((state >> 16) % 5 == 0 ? (state >> 8)
                                                          : 'a' + (i / 9) % 4);
  }

  return data;
}

// The entries into any sink: a tar writer's output.
void writeEntries(archive::TarWriter &tar, const std::vector<Piece> &pieces) {
  std::string error;

  for (const Piece &piece : pieces) {
    archive::TarEntry entry;
    entry.path = piece.path;
    entry.mode = 0644;
    entry.size = piece.size;
    entry.type = archive::TarEntry::FILE;
    entry.mtime = 1700000000;
    Bytes data = content(piece);
    REQUIRE(tar.begin(entry, error));

    // In pieces of 3000 bytes, so that blocks are cut in the middle of a
    // write.
    for (size_t pos = 0; pos < data.size(); pos += 3000)
      REQUIRE(tar.write(data.data() + pos,
                        std::min<size_t>(3000, data.size() - pos), error));

    REQUIRE(tar.end(error));
  }
}

// The tar archive that the entries make.
Bytes expectedTar(const std::vector<Piece> &pieces) {
  compress::MemorySink sink;
  archive::TarWriter tar(sink);
  writeEntries(tar, pieces);
  std::string error;
  REQUIRE(tar.finish(error));
  return sink.bytes;
}

// Writes the entries to a file with a pool of 'slots' threads.
Bytes writeFile(const std::vector<Piece> &pieces, unsigned slots, int level,
                size_t blockSize, const std::string &name) {
  const std::string path = ut::tmpDir() + "/" + name;
  extract::ThreadBudget budget(slots);
  extract::BlockPool pool(budget, slots, slots + 2);
  extract::OutputFile file(pool, level, blockSize);
  std::string error;
  REQUIRE(file.open(path, error));
  writeEntries(file.tar(), pieces);
  REQUIRE(file.finish(error));
  Bytes packed;
  REQUIRE(util::readFile(path, packed));
  return packed;
}

void checkStream(const Bytes &packed, const Bytes &tar, size_t blocks) {
  Bytes output;
  std::string error;
  REQUIRE(compress::decodeXz(packed.data(), packed.size(), output,
                             tar.size() + 1, error));
  CHECK(output == tar);
  const std::string path = ut::tmpDir() + "/check.xz";
  REQUIRE(util::writeFile(path, packed));
  const ut::RunResult test = ut::runProcess(
      {"xz", "-t", path}, {"PATH=/usr/bin:/bin:/usr/sbin"});

  // Without an xz tool the process cannot start.
  if (test.exitCode == 127 || test.exitCode == -1)
    return;

  CHECK_EQ(test.exitCode, 0);
  const ut::RunResult list = ut::runProcess(
      {"xz", "--list", "--robot", path}, {"PATH=/usr/bin:/bin:/usr/sbin"});
  CHECK_CONTAINS(list.out, "totals\t1\t" + std::to_string(blocks) + "\t");
}

} // unnamed namespace

TEST("a tarball has the same bytes for any number of threads") {
  const std::vector<Piece> pieces = {
      {"sdk/a", 150000, 1}, {"sdk/b", 7, 2}, {"sdk/c", 400000, 3}};
  const Bytes tar = expectedTar(pieces);
  const size_t blockSize = 100000;
  const size_t blocks = (tar.size() + blockSize - 1) / blockSize;
  CHECK(blocks > 5);

  Bytes first = writeFile(pieces, 1, 1, blockSize, "one.xz");
  checkStream(first, tar, blocks);

  for (unsigned slots : {2u, 3u, 8u}) {
    ut::Context context(std::to_string(slots) + " slots");
    CHECK(writeFile(pieces, slots, 1, blockSize, "many.xz") == first);
  }

  // Python reads it too.
  harness::requirePython();
  REQUIRE(util::writeFile(ut::tmpDir() + "/expected.tar", tar));
  harness::runPython(
      "import lzma, sys\n"
      "assert lzma.decompress(open(sys.argv[1], 'rb').read()) == "
      "open(sys.argv[2], 'rb').read()\n",
      {ut::tmpDir() + "/one.xz", ut::tmpDir() + "/expected.tar"});
}

TEST("the file says how much input is sent to the encoders and how much is "
     "compressed") {
  const std::vector<Piece> pieces = {{"sdk/a", 250000, 1}, {"sdk/b", 90000, 2}};
  const size_t blockSize = 100000;
  extract::ThreadBudget budget(2);
  extract::BlockPool pool(budget, 2, 4);
  extract::OutputFile file(pool, 1, blockSize);
  std::string error;
  REQUIRE(file.open(ut::tmpDir() + "/progress.xz", error));
  CHECK_EQ(file.inputSent(), 0u);
  CHECK_EQ(file.inputEncoded(), 0u);
  writeEntries(file.tar(), pieces);
  REQUIRE(file.flush(error));

  // Everything is sent after flush(), and the last blocks may still run.
  const uint64_t tarBytes = file.tar().bytesWritten();
  CHECK_EQ(file.inputSent(), tarBytes);
  CHECK(file.inputEncoded() <= file.inputSent());

  REQUIRE(file.finish(error));
  CHECK_EQ(file.inputEncoded(), tarBytes);
  CHECK_EQ(file.blocksLeft(), 0u);
}

TEST("a tarball with one block, with none but the end, and one that ends "
     "at a block boundary") {
  // One block.
  std::vector<Piece> pieces = {{"a", 1000, 4}};
  Bytes tar = expectedTar(pieces);
  checkStream(writeFile(pieces, 3, 1, 1 << 20, "p1.xz"), tar, 1);

  // No entry: the 1024 bytes of the end of a tar archive.
  pieces.clear();
  tar = expectedTar(pieces);
  CHECK_EQ(tar.size(), static_cast<size_t>(1024));
  checkStream(writeFile(pieces, 3, 1, 1 << 20, "p2.xz"), tar, 1);

  // The tar archive is as long as two blocks: the second block is the last
  // and there is no empty third. 4096 and 5120 bytes for the entries, 1024
  // for the end.
  const size_t blockSize = 5120;
  pieces.push_back(Piece{"b", 512 * 7, 5});
  pieces.push_back(Piece{"c", 512 * 9, 6});
  tar = expectedTar(pieces);
  CHECK_EQ(tar.size(), 2 * blockSize);
  checkStream(writeFile(pieces, 2, 1, blockSize, "p3.xz"), tar, 2);

  // One byte more makes a third block.
  pieces.back().size += 1;
  tar = expectedTar(pieces);
  CHECK_EQ(tar.size(), 2 * blockSize + 512);
  checkStream(writeFile(pieces, 2, 1, blockSize, "p4.xz"), tar, 3);
}

TEST("a tarball that cannot be created, and one that is abandoned") {
  extract::ThreadBudget budget(2);
  extract::BlockPool pool(budget, 2, 4);
  std::string error;
  {
    extract::OutputFile file(pool, 1, 4096);
    CHECK(!file.open(ut::tmpDir() + "/missing/dir/x.xz", error));
    CHECK(!error.empty());
  }

  // Blocks that are in the pool when the file is abandoned are dropped.
  {
    extract::OutputFile file(pool, 1, 4096);
    REQUIRE(file.open(ut::tmpDir() + "/abandoned.xz", error));
    writeEntries(file.tar(), {{"a", 50000, 8}});
    file.abandon();
    CHECK(!file.isOpen());
  }

  // An aborted pool fails the writer instead of hanging.
  extract::OutputFile file(pool, 1, 4096);
  REQUIRE(file.open(ut::tmpDir() + "/aborted.xz", error));
  pool.abort();
  archive::TarEntry entry;
  entry.path = "a";
  entry.mode = 0644;
  entry.size = 100000;
  entry.type = archive::TarEntry::FILE;
  bool failed = !file.tar().begin(entry, error);
  Bytes data(100000, 'x');

  if (!failed)
    failed = !file.tar().write(data.data(), data.size(), error);

  if (!failed)
    failed = !file.tar().end(error);

  if (!failed)
    failed = !file.finish(error);

  CHECK(failed);
}

#ifndef _WIN32
// /dev/full accepts the open and refuses every write (disk full).
TEST("a full disk is an error and not a hang") {
  extract::ThreadBudget budget(2);
  extract::BlockPool pool(budget, 2, 4);
  std::string error;

  // xz: the header of the stream cannot be written.
  {
    extract::OutputFile file(pool, 1, 4096);
    CHECK(!file.open("/dev/full", error));
    CHECK_CONTAINS(error, "cannot write the file");
    CHECK(!file.isOpen());
  }

  // gzip has no header: the blocks fail, one after the other, and the
  // tarball ends with the error. Several blocks and slots, so that a failed
  // block is dropped while others run.
  for (extract::OutputFormat format :
       {extract::FORMAT_GZ, extract::FORMAT_XZ}) {
    ut::Context context(format == extract::FORMAT_GZ ? "gzip" : "xz");
    const std::string target =
        format == extract::FORMAT_GZ ? std::string("/dev/full")
                                     : ut::tmpDir() + "/full.xz";
    extract::OutputFile file(pool, 1, 4096, format);
    REQUIRE(file.open(target, error));

    // The writes stop at the first block that failed: the data of the tar
    // archive is put in until a call fails, which is the point of the test.
    std::string putError;
    archive::TarEntry entry;
    entry.path = "a";
    entry.mode = 0644;
    entry.size = 200000;
    entry.type = archive::TarEntry::FILE;
    bool put = file.tar().begin(entry, putError);
    const Bytes data(3000, 'x');

    for (size_t pos = 0; put && pos < entry.size; pos += data.size())
      put = file.tar().write(data.data(),
                             std::min<size_t>(data.size(), entry.size - pos),
                             putError);

    if (put)
      put = file.tar().end(putError);

    error.clear();
    const bool ok = file.finish(error);

    if (format == extract::FORMAT_GZ) {
      CHECK(!ok);
      CHECK_EQ(file.failureText(), "/dev/full: cannot write the file");
    } else {
      CHECK(ok);
      CHECK_EQ(error, "");
      CHECK_EQ(file.failureText(), "");
    }

    CHECK_EQ(file.blocksLeft(), 0u);
  }
}
#endif

TEST("finish() of a file that is not open, and of one that is finished") {
  extract::ThreadBudget budget(1);
  extract::BlockPool pool(budget, 1, 2);
  extract::OutputFile file(pool, 1, 4096);
  std::string error;
  CHECK(!file.finish(error));
  CHECK_CONTAINS(error, "not open");

  REQUIRE(file.open(ut::tmpDir() + "/twice.xz", error));
  writeEntries(file.tar(), {{"a", 100, 11}});
  REQUIRE(file.finish(error));
  CHECK(!file.isOpen());
  CHECK(!file.finish(error));
}

TEST("an aborted pool runs the queued jobs as cancelled and refuses more") {
  class Marking : public extract::BlockJob {
  public:
    Marking(std::atomic<int> &normal, std::atomic<int> &cancelled)
        : normal(normal), cancelled(cancelled) {}

    void run(bool wasCancelled) override {
      (wasCancelled ? cancelled : normal)++;
    }

  private:
    std::atomic<int> &normal;
    std::atomic<int> &cancelled;
  };

  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  extract::ThreadBudget budget(1);

  {
    // The only slot is held, so the worker waits for it while all three jobs
    // stay in the queue.
    std::unique_ptr<extract::BudgetSlot> held(
        new extract::BudgetSlot(&budget));
    extract::BlockPool pool(budget, 1, 4);

    for (int i = 0; i < 3; i++)
      REQUIRE(pool.submit(std::unique_ptr<extract::BlockJob>(
          new Marking(normal, cancelled))));

    pool.abort();
    CHECK(!pool.submit(std::unique_ptr<extract::BlockJob>(
        new Marking(normal, cancelled))));
    held.reset();
  }

  // The destructor waits for the queue: every job ran once, as cancelled,
  // also the one whose worker was already waiting for the slot.
  CHECK_EQ(normal.load(), 0);
  CHECK_EQ(cancelled.load(), 3);
}

TEST("a job waiting for a slot is cancelled by abort") {
  struct Marking : public extract::BlockJob {
    Marking(std::atomic<int> &normal, std::atomic<int> &cancelled)
        : normal(normal), cancelled(cancelled) {}

    void run(bool wasCancelled) override {
      (wasCancelled ? cancelled : normal)++;
    }

    std::atomic<int> &normal;
    std::atomic<int> &cancelled;
  };

  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  extract::ThreadBudget budget(1);
  std::unique_ptr<extract::BudgetSlot> held(new extract::BudgetSlot(&budget));

  {
    extract::BlockPool pool(budget, 1, 1);
    REQUIRE(pool.submit(
        std::unique_ptr<extract::BlockJob>(new Marking(normal, cancelled))));
    pool.abort();
    held.reset();
  }

  CHECK_EQ(normal.load(), 0);
  CHECK_EQ(cancelled.load(), 1);
}

TEST("the busy threads never exceed the slots") {
  const unsigned slots = 3;
  const int jobs = 40;
  extract::ThreadBudget budget(slots);
  std::atomic<int> busy(0);
  std::atomic<int> most(0);
  std::atomic<int> finished(0);

  class Counting : public extract::BlockJob {
  public:
    Counting(std::atomic<int> &busy, std::atomic<int> &most,
             std::atomic<int> &finished)
        : busy(busy), most(most), finished(finished) {}

    void run(bool cancelled) override {
      if (!cancelled) {
        int now = ++busy;
        int seen = most.load();

        while (now > seen && !most.compare_exchange_weak(seen, now)) {
        }

        platform::sleepMilliseconds(5);
        --busy;
      }

      ++finished;
    }

  private:
    std::atomic<int> &busy;
    std::atomic<int> &most;
    std::atomic<int> &finished;
  };

  // More threads than slots.
  extract::BlockPool pool(budget, 8, 20);

  for (int i = 0; i < jobs; i++)
    REQUIRE(pool.submit(std::unique_ptr<extract::BlockJob>(
        new Counting(busy, most, finished))));

  while (finished.load() != jobs)
    platform::sleepMilliseconds(5);

  CHECK(most.load() >= 2);
  CHECK(most.load() <= static_cast<int>(slots));
}
