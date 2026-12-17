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

#include <cerrno>
#include <cstring>

namespace extract {

OutputFile::OutputFile()
    : fileSink(file), encoderSink(encoder), opened(false) {}

OutputFile::~OutputFile() { abandon(); }

bool OutputFile::open(const std::string &path, int level, unsigned threads,
                      uint64_t blockSize, std::string &error) {
  if (!file.open(path)) {
    error = path + ": " + strerror(errno);
    return false;
  }

  compress::XzEncoderOptions options;
  options.level = level;
  options.threads = threads;
  options.blockSize = blockSize;

  if (!encoder.begin(options, fileSink, error)) {
    file.close();
    return false;
  }

  queue.reset(new AsyncSink(encoderSink, QueueBytes));

  if (!queue->start()) {
    error = "cannot start a thread";
    std::string ignored;
    encoder.finish(ignored);
    file.close();
    return false;
  }

  writer.reset(new archive::TarWriter(*queue));
  opened = true;
  return true;
}

bool OutputFile::finish(std::string &error) {
  bool ok = writer->finish(error);

  // The queue is emptied into the encoder before the encoder ends.
  if (!queue->close() && ok) {
    error = "cannot compress or write the data";
    ok = false;
  }

  ok = encoder.finish(error) && ok;
  opened = false;

  if (!file.close() && ok) {
    error = "cannot write the file";
    ok = false;
  }

  return ok;
}

void OutputFile::abandon() {
  if (!opened)
    return;

  // The encoder ends its threads when it is destroyed; its output goes to a
  // file that is closed here and then removed by the caller.
  opened = false;
  std::string ignored;
  queue->abort();
  encoder.finish(ignored);
  file.close();
}

} // namespace extract
