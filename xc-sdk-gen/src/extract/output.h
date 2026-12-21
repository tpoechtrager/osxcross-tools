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

#ifndef XC_SDK_GEN_EXTRACT_OUTPUT_H
#define XC_SDK_GEN_EXTRACT_OUTPUT_H

// One tarball that is written. The tar entries are cut into blocks of
// 'blockSize' bytes, which the threads of a shared util::WorkerPool compress
// independently. The block that completes next in the order of the file is
// written by the thread that finishes it, so no thread is needed for the file.
//
// The memory of a tarball is one block of input that is being filled, plus
// the blocks that are queued or running in the pool (counted by the pool),
// plus the compressed blocks that wait for an earlier one. The blocks that
// were sent and are not written yet (all of those) are bounded by
// 'maxBlocks': when that many are outstanding, the thread that fills the
// next block waits until the file has written one. Without this a slow
// output would let the finished blocks pile up while the pool, which counts
// only the jobs that run, keeps taking new ones. With the gzip
// format each block is one gzip member, and the file is the members one after
// the other (no header and no trailer).

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <string>

#include "common/base/platform/platform.h"
#include "common/base/util/worker-pool.h"
#include "common/formats/archive/tar.h"
#include "common/formats/compress/sink.h"
#include "common/formats/compress/xz.h"
#include "extract/extractor.h"

namespace extract {

class OutputFile {
public:
  // 'blockSize' is the size of the blocks of input; the pool must outlive the
  // object. 'maxBlocks' is the number of blocks that may be sent and not
  // written (0: no bound).
  OutputFile(util::WorkerPool &pool, int level, size_t blockSize,
             OutputFormat format = FORMAT_XZ, size_t maxBlocks = 0);

  // Waits for the blocks that are still in the pool.
  ~OutputFile();

  OutputFile(const OutputFile &) = delete;
  OutputFile &operator=(const OutputFile &) = delete;

  // Creates the file and writes the header of the stream. open() truncates
  // an existing file; create() needs a new one and fails with errno EEXIST
  // if the path is taken (see platform::FileWriter::create()).
  bool open(const std::string &path, std::string &error);
  bool create(const std::string &path, std::string &error);

  archive::TarWriter &tar() { return *writer; }
  const archive::TarWriter &tar() const { return *writer; }

  // Writes the end of the tar archive and sends the last block to the pool.
  // Calling it for all tarballs before finish() keeps the pool busy.
  bool flush(std::string &error);

  // Waits until all blocks are written, writes the index and the footer
  // and closes the file. After an error the file is closed as well.
  bool finish(std::string &error);

  // Closes the file without finishing it; waits for the blocks in the pool.
  void abandon();

  bool isOpen() const { return opened; }

  // Why the file failed, with its path; empty if it did not.
  std::string failureText() const;

  // The bytes of the file so far (the whole file after finish()). May be
  // called while blocks are written.
  uint64_t fileBytes() const;

  // The blocks that were sent to the pool and are not written yet.
  size_t blocksLeft() const;

  // The bytes of input that were sent to the pool, and those that are
  // compressed: the blocks that are finished (written or waiting for an
  // earlier block) and, with xz, the part of the running blocks that the
  // encoders have taken. The difference is what is still to do.
  uint64_t inputSent() const;
  uint64_t inputEncoded() const;

  // The seconds from the first block that went to the pool until the last one
  // was written (until now, while blocks are still written); 0 before the
  // first block.
  double activeSeconds() const;

private:
  struct Result {
    Result() : ok(false), inputSize(0) {}

    bool ok;
    std::string error;
    size_t inputSize;
    compress::XzBlock block;
  };

  class BlockSink : public compress::Sink {
  public:
    explicit BlockSink(OutputFile &owner) : owner(owner), used(0) {}
    bool write(const uint8_t *data, size_t size) override;

    // Sends the block that is being filled, if it has data.
    bool flush();

  private:
    OutputFile &owner;
    std::unique_ptr<uint8_t[]> buffer;
    size_t used;
  };

  class Job;

  bool start(const std::string &path, bool exclusive, std::string &error);
  bool submit(std::unique_ptr<uint8_t[]> data, size_t size);
  void complete(size_t sequence, Result &result);
  void waitForJobs();
  void fail(const std::string &text);

  util::WorkerPool &pool;
  const int level;
  const size_t blockSize;
  const OutputFormat format;
  const size_t maxBlocks;
  platform::FileWriter file;
  std::string filePath;
  compress::XzStream stream;
  BlockSink sink;
  std::unique_ptr<archive::TarWriter> writer;
  bool opened;
  bool flushed;
  uint64_t outputBytes;
  bool timing;
  std::chrono::steady_clock::time_point firstBlock;
  std::chrono::steady_clock::time_point lastBlock;

  mutable platform::Mutex mutex;
  platform::Condition changed;
  // Compressed blocks that wait for the ones before them.
  std::map<size_t, Result> ready;
  uint64_t sentBytes;    // input of the blocks sent to the pool
  uint64_t encodedBytes; // input of the blocks that are compressed
  // Input that the xz encoders of the running blocks have taken so far; a
  // finished block moves its bytes to encodedBytes.
  std::atomic<uint64_t> runningInput;
  size_t submitted;  // blocks sent to the pool
  size_t written;    // blocks that the file has, or that were dropped
  size_t running;    // jobs of this file that have not returned
  bool writing;      // a thread writes the blocks that are ready
  bool failed;
  std::string failure;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_OUTPUT_H
