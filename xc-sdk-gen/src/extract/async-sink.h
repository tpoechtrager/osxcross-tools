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

#ifndef XC_SDK_GEN_EXTRACT_ASYNC_SINK_H
#define XC_SDK_GEN_EXTRACT_ASYNC_SINK_H

// A sink that passes the bytes on to another sink on a thread of its own,
// through a queue of a fixed size (the bytes that wait for it, and one
// piece). The thread that writes does not wait for
// the other sink as long as the queue has room. Several tarballs are written
// from one stream of entries, and the encoder of one of them (which takes the
// input into the buffer of a worker, one block at a time) would stop the
// others if the writer had to wait for it.

#include <deque>
#include <string>
#include <vector>

#include "common/platform/platform.h"
#include "compress/sink.h"

namespace extract {

class AsyncSink : public compress::Sink {
public:
  // 'capacity' is the number of bytes that the queue holds.
  AsyncSink(compress::Sink &target, size_t capacity);
  ~AsyncSink();

  AsyncSink(const AsyncSink &) = delete;
  AsyncSink &operator=(const AsyncSink &) = delete;

  // Starts the thread.
  bool start();

  // Takes the bytes; blocks while the queue is full. False after the target
  // failed or after close().
  bool write(const uint8_t *data, size_t size) override;

  // Ends the input, waits until the target has everything and joins the
  // thread. False if the target failed.
  bool close();

  // Stops at once and discards what is queued.
  void abort();

private:
  void work();
  bool push(std::vector<uint8_t> &piece);

  compress::Sink &target;
  size_t capacity;
  platform::Mutex mutex;
  platform::Condition changed;
  std::deque<std::vector<uint8_t> > queue;
  // The small writes of the caller are collected here and queued together,
  // so that the lock is taken once for many entries.
  std::vector<uint8_t> staging;
  size_t queued;
  bool closed;
  bool failed;
  bool running;
  platform::Thread thread;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_ASYNC_SINK_H
