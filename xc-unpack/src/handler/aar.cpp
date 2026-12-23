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

#include <algorithm>
#include <vector>

#include "handler/aar-session.h"
#include "handler/stream.h"

namespace handler {

namespace {

Status run(Context &context, AarSession::Mode mode,
           ExtractSession *extraction = nullptr) {
  AarSession session(context, mode, extraction);
  std::vector<uint8_t> buffer(PieceSize);
  const archive::Source &source = *context.source;

  for (uint64_t position = 0; position < source.size() && !session.done();) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), source.size() - position));

    if (!source.read(position, buffer.data(), part, context.error) ||
        !session.feed(buffer.data(), part))
      return FAILED;

    position += part;
  }

  // The stream is the file: chunks that are stored as they are, for the
  // second read of the data of hard links.
  std::vector<archive::PbzxChunk> chunks;

  for (uint64_t position = 0;
       mode == AarSession::EXTRACT && position < source.size();) {
    archive::PbzxChunk chunk;
    chunk.offset = chunk.start = position;
    chunk.size = chunk.storedSize =
        std::min<uint64_t>(PieceSize, source.size() - position);
    chunk.raw = true;
    chunks.push_back(chunk);
    position += chunk.size;
  }

  return session.finish(source, chunks, nullptr);
}

class AarFormatHandler : public Handler {
public:
  detect::Format format() const override { return detect::AAR; }

  Status info(Context &context) override;
  Status list(Context &context) override {
    return run(context, AarSession::LIST);
  }
  Status cat(Context &context) override {
    if (!context.request.hasPath) {
      context.error = "Apple Archive streams need a path (see 'ls')";
      return FAILED;
    }

    return run(context, AarSession::CAT);
  }
  Status extract(Context &context) override {
    ExtractSession extraction(context);

    if (!extraction.open())
      return FAILED;

    return run(context, AarSession::EXTRACT, &extraction);
  }
};

class CountHandler : public archive::AarHandler {
public:
  CountHandler() : files(0), directories(0), links(0), other(0), bytes(0) {}

  Action entry(const archive::AarEntry &entry) override {
    if (entry.isRegular()) {
      files++;
      bytes += entry.size;
    } else if (entry.isDirectory()) {
      directories++;
    } else if (entry.isSymlink()) {
      links++;
    } else {
      other++;
    }

    return SKIP_DATA;
  }

  size_t files, directories, links, other;
  uint64_t bytes;
};

Status AarFormatHandler::info(Context &context) {
  CountHandler counter;
  archive::AarReader reader(counter);
  reader.start(0);
  std::vector<uint8_t> buffer(PieceSize);
  const archive::Source &source = *context.source;

  for (uint64_t position = 0; position < source.size();) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), source.size() - position));

    if (!source.read(position, buffer.data(), part, context.error) ||
        !reader.feed(buffer.data(), part, context.error))
      return FAILED;

    position += part;
  }

  if (!reader.finish(context.error))
    return FAILED;

  context.output.print("format: Apple Archive stream\n");
  context.output.print("entries: %llu files, %llu directories, %llu symbolic "
                       "links, %llu other; %llu bytes of file data\n",
                       io::number(counter.files),
                       io::number(counter.directories),
                       io::number(counter.links), io::number(counter.other),
                       io::number(counter.bytes));
  context.output.checked("the record structure of the whole stream");
  context.output.notChecked("the contents of the entries (an Apple Archive "
                            "has no checksums)");
  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createAarHandler() {
  return std::unique_ptr<Handler>(new AarFormatHandler());
}

} // namespace handler
