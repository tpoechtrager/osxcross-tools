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

#include "extract/async-sink.h"

#include <algorithm>

namespace extract {

AsyncSink::AsyncSink(compress::Sink &target, size_t capacity)
    : target(target), capacity(capacity), queued(0), closed(false),
      failed(false), running(false) {}

AsyncSink::~AsyncSink() { abort(); }

bool AsyncSink::start() {
  running = thread.start([this]() { work(); });
  return running;
}

bool AsyncSink::push(std::vector<uint8_t> &piece) {
  platform::MutexLock lock(mutex);

  // A piece that is larger than the queue waits for an empty queue.
  while (!failed && !closed && queued != 0 && queued + piece.size() > capacity)
    changed.wait(mutex);

  if (failed || closed)
    return false;

  queued += piece.size();
  queue.push_back(std::vector<uint8_t>());
  queue.back().swap(piece);
  changed.notifyAll();
  return true;
}

bool AsyncSink::write(const uint8_t *data, size_t size) {
  const size_t stagingBytes = 256 * 1024;
  staging.insert(staging.end(), data, data + size);

  if (staging.size() < stagingBytes)
    return !failed;

  return push(staging);
}

void AsyncSink::work() {
  for (;;) {
    std::vector<uint8_t> piece;

    {
      platform::MutexLock lock(mutex);

      while (queue.empty() && !closed && !failed)
        changed.wait(mutex);

      if (failed || (queue.empty() && closed))
        return;

      piece.swap(queue.front());
      queue.pop_front();
    }

    bool ok = target.write(piece.data(), piece.size());
    platform::MutexLock lock(mutex);
    queued -= piece.size();

    if (!ok)
      failed = true;

    changed.notifyAll();
  }
}

bool AsyncSink::close() {
  if (!staging.empty())
    push(staging);

  {
    platform::MutexLock lock(mutex);
    closed = true;
    changed.notifyAll();
  }

  thread.join();
  running = false;
  platform::MutexLock lock(mutex);
  return !failed;
}

void AsyncSink::abort() {
  staging.clear();

  {
    platform::MutexLock lock(mutex);
    failed = true;
    closed = true;
    queue.clear();
    changed.notifyAll();
  }

  thread.join();
  running = false;
}

} // namespace extract
