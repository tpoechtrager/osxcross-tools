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
#include <cerrno>
#include <cstring>
#include <utility>

#include "common/formats/compress/gzip.h"

namespace extract {

// Compresses one block. It owns the input until it has been compressed.
class OutputFile::Job : public util::WorkerJob {
public:
  Job(OutputFile &owner, size_t sequence, std::unique_ptr<uint8_t[]> data,
      size_t size)
      : owner(owner), sequence(sequence), data(std::move(data)), size(size) {}

  void run(bool cancelled) override {
    Result result;
    result.inputSize = size;

    if (cancelled)
      result.error = "cancelled";
    else if (owner.format == FORMAT_GZ)
      result.ok = compress::encodeGzipBlock(owner.level, data.get(), size,
                                            result.block.data, result.error);
    else
      result.ok = compress::encodeXzBlock(owner.level, data.get(), size,
                                          result.block, result.error,
                                          &owner.runningInput);

    data.reset();
    owner.complete(sequence, result);
  }

private:
  OutputFile &owner;
  size_t sequence;
  std::unique_ptr<uint8_t[]> data;
  size_t size;
};

bool OutputFile::BlockSink::write(const uint8_t *bytes, size_t size) {
  while (size != 0) {
    if (!buffer)
      buffer.reset(new uint8_t[owner.blockSize]);

    const size_t part = std::min(size, owner.blockSize - used);
    memcpy(buffer.get() + used, bytes, part);
    used += part;
    bytes += part;
    size -= part;

    // A full block is sent at once, so that a stream that ends at a block
    // boundary has no empty block.
    if (used == owner.blockSize && !flush())
      return false;
  }

  return true;
}

bool OutputFile::BlockSink::flush() {
  if (used == 0)
    return true;

  const size_t size = used;
  used = 0;
  return owner.submit(std::move(buffer), size);
}

OutputFile::OutputFile(util::WorkerPool &pool, int level, size_t blockSize,
                       OutputFormat format, size_t maxBlocks)
    : pool(pool), level(level), blockSize(blockSize), format(format),
      maxBlocks(maxBlocks), sink(*this), opened(false), flushed(false),
      outputBytes(0), timing(false), sentBytes(0), encodedBytes(0),
      runningInput(0), submitted(0), written(0), running(0), writing(false),
      failed(false) {}

OutputFile::~OutputFile() { abandon(); }

bool OutputFile::open(const std::string &path, std::string &error) {
  return start(path, false, error);
}

bool OutputFile::create(const std::string &path, std::string &error) {
  return start(path, true, error);
}

bool OutputFile::start(const std::string &path, bool exclusive,
                       std::string &error) {
  filePath = path;

  if (!(exclusive ? file.create(path) : file.open(path))) {
    const int number = errno;
    error = path + ": " + strerror(number);
    errno = number;
    return false;
  }

  std::vector<uint8_t> header;

  if (format == FORMAT_XZ) {
    stream.header(header);

    if (header.empty() || !file.write(header.data(), header.size())) {
      error = path + ": cannot write the file";
      file.close();

      // PendingFiles removes only the files that were made completely.
      if (exclusive)
        platform::removeFile(path);

      return false;
    }
  }

  outputBytes = header.size();
  writer.reset(new archive::TarWriter(sink));
  opened = true;
  return true;
}

void OutputFile::fail(const std::string &text) {
  if (!failed)
    failure = text;

  failed = true;
}

bool OutputFile::submit(std::unique_ptr<uint8_t[]> data, size_t size) {
  size_t sequence;

  {
    platform::MutexLock lock(mutex);

    // Wait for the file: complete() counts a block as written, or dropped
    // after a failure, and wakes this thread.
    while (!failed && maxBlocks != 0 && submitted - written >= maxBlocks)
      changed.wait(mutex);

    if (failed)
      return false;

    sequence = submitted++;
    sentBytes += size;
    running++;

    if (!timing) {
      timing = true;
      firstBlock = std::chrono::steady_clock::now();
      lastBlock = firstBlock;
    }
  }

  std::unique_ptr<util::WorkerJob> job(
      new Job(*this, sequence, std::move(data), size));

  if (pool.submit(std::move(job)))
    return true;

  // The pool did not take the job, so it will not run.
  platform::MutexLock lock(mutex);
  submitted--;
  sentBytes -= size;
  running--;
  fail("cannot compress the data");
  changed.notifyAll();
  return false;
}

// Called by the job of block 'sequence' when it ends. Writes the blocks that
// are ready in the order of the file, unless another thread does it.
void OutputFile::complete(size_t sequence, Result &result) {
  platform::MutexLock lock(mutex);
  encodedBytes += result.inputSize;

  if (format == FORMAT_XZ && result.ok)
    runningInput -= result.inputSize;
  ready[sequence] = std::move(result);

  if (writing) {
    running--;
    changed.notifyAll();
    return;
  }

  writing = true;

  for (;;) {
    std::map<size_t, Result>::iterator it = ready.find(written);

    if (it == ready.end())
      break;

    Result block = std::move(it->second);
    ready.erase(it);
    const bool skip = failed;
    mutex.unlock();
    std::string error;
    bool ok = block.ok;

    if (skip)
      ok = true; // dropped, the failure is known
    else if (!block.ok)
      error = block.error;
    else if (format == FORMAT_XZ && !stream.add(block.block, error))
      ok = false;
    else if (!file.write(block.block.data.data(), block.block.data.size())) {
      error = filePath + ": cannot write the file";
      ok = false;
    }

    const size_t blockBytes = block.block.data.size();
    block = Result();
    mutex.lock();

    if (!ok)
      fail(error);
    else if (!skip)
      outputBytes += blockBytes;

    lastBlock = std::chrono::steady_clock::now();

    written++;
    changed.notifyAll();
  }

  writing = false;
  running--;
  changed.notifyAll();
}

std::string OutputFile::failureText() const {
  platform::MutexLock lock(mutex);
  return failed ? failure : std::string();
}

uint64_t OutputFile::fileBytes() const {
  platform::MutexLock lock(mutex);
  return outputBytes;
}

size_t OutputFile::blocksLeft() const {
  platform::MutexLock lock(mutex);
  return submitted - written;
}

uint64_t OutputFile::inputSent() const {
  platform::MutexLock lock(mutex);
  return sentBytes;
}

uint64_t OutputFile::inputEncoded() const {
  platform::MutexLock lock(mutex);
  return std::min(encodedBytes + runningInput.load(), sentBytes);
}

double OutputFile::activeSeconds() const {
  platform::MutexLock lock(mutex);

  if (!timing)
    return 0;

  // While blocks are written, up to now.
  const bool busy = written != submitted || writing;
  const std::chrono::steady_clock::time_point end =
      busy ? std::chrono::steady_clock::now() : lastBlock;
  return std::chrono::duration<double>(end - firstBlock).count();
}

bool OutputFile::flush(std::string &error) {
  if (!opened || flushed) {
    platform::MutexLock lock(mutex);

    if (failed)
      error = failure;

    return !failed;
  }

  flushed = true;
  bool ok = writer->finish(error);

  if (ok && !sink.flush()) {
    platform::MutexLock lock(mutex);
    error = failed ? failure : "cannot compress the data";
    ok = false;
  }

  return ok;
}

void OutputFile::waitForJobs() {
  platform::MutexLock lock(mutex);

  while (running != 0 || writing)
    changed.wait(mutex);
}

bool OutputFile::finish(std::string &error) {
  if (!opened) {
    error = "the output file is not open";
    return false;
  }

  bool ok = flush(error);

  {
    platform::MutexLock lock(mutex);

    // Every submitted block is written or dropped, also after a failure.
    while (written != submitted || writing)
      changed.wait(mutex);

    if (failed && ok) {
      error = failure;
      ok = false;
    }
  }

  if (ok && format == FORMAT_XZ) {
    std::vector<uint8_t> trailer;

    if (!stream.trailer(trailer, error))
      ok = false;
    else if (!file.write(trailer.data(), trailer.size())) {
      error = filePath + ": cannot write the file";
      ok = false;
    } else {
      outputBytes += trailer.size();
    }
  }

  waitForJobs();
  opened = false;

  if (!file.close() && ok) {
    error = filePath + ": cannot write the file";
    ok = false;
  }

  return ok;
}

void OutputFile::abandon() {
  if (!opened) {
    waitForJobs();
    return;
  }

  // The file is closed here and then removed by the caller. The blocks that
  // are in the pool are dropped when they come out.
  {
    platform::MutexLock lock(mutex);
    fail("abandoned");
  }

  waitForJobs();
  opened = false;
  file.close();
}

} // namespace extract
