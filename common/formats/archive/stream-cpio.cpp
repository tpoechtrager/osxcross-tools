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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/archive/stream-cpio.h"

#include <algorithm>

#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/xz.h"

namespace archive {

namespace {

// Reads a source from the start to its end.
class SourceInput : public compress::StreamInput {
public:
  explicit SourceInput(const Source &source) : source(source), position(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override {
    count = static_cast<size_t>(
        std::min<uint64_t>(capacity, source.size() - position));

    if (!source.read(position, buffer, count, error))
      return false;

    position += count;
    return true;
  }

private:
  const Source &source;
  uint64_t position;
};

// Gives the decoded bytes to the cpio reader. Its error is kept, because the
// decoder reports only that its output failed.
class CpioSink : public compress::Sink {
public:
  CpioSink(CpioReader &reader, std::string &readerError)
      : reader(reader), readerError(readerError) {}

  bool write(const uint8_t *data, size_t size) override {
    if (!reader.feed(data, size, readerError))
      return false;

    // The handler has what it wanted: stop decoding.
    return !reader.stopped();
  }

private:
  CpioReader &reader;
  std::string &readerError;
};

} // unnamed namespace

bool readCpioStream(CpioCompression compression, const Source &source,
                    CpioHandler &handler, std::string &error) {
  CpioReader reader(handler);
  reader.start(0);
  std::string readerError;
  SourceInput input(source);
  CpioSink sink(reader, readerError);
  bool ok;

  switch (compression) {
  case CPIO_XZ:
    ok = compress::decodeXzStream(input, sink, error);
    break;
  case CPIO_BZIP2:
    ok = compress::decodeBzip2Stream(input, sink, error);
    break;
  default:
    ok = compress::decodeGzipStream(input, sink, error);
    break;
  }

  if (!ok) {
    if (reader.stopped())
      return true;

    if (!readerError.empty())
      error = readerError;

    return false;
  }

  if (!reader.finished() && !reader.stopped()) {
    error = "the cpio archive ends without its trailer";
    return false;
  }

  return true;
}

} // namespace archive
