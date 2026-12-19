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

#include "handler/handler.h"
#include "handler/stream.h"

namespace handler {

namespace {

class CountingSink : public compress::Sink {
public:
  CountingSink() : bytes(0) {}

  bool write(const uint8_t *, size_t size) override {
    bytes += size;
    return true;
  }

  uint64_t bytes;
};

class GzipHandler : public Handler {
public:
  detect::Format format() const override { return detect::GZIP; }

  Status info(Context &context) override;
  Status cat(Context &context) override;

protected:
  std::string hint(const char *command) const override {
    return std::string(command) == "ls" || std::string(command) == "x"
               ? "the content is not a cpio archive; 'cat' writes the "
                 "decoded stream"
               : std::string();
  }
};

Status GzipHandler::info(Context &context) {
  uint8_t header[10];

  if (context.source->size() < sizeof(header) ||
      !context.source->read(0, header, sizeof(header), context.error)) {
    if (context.error.empty())
      context.error = "too short for a gzip stream";

    return FAILED;
  }

  SourceInput input(*context.source);
  CountingSink sink;

  if (!compress::decodeGzipStream(input, sink, context.error))
    return FAILED;

  io::Output &out = context.output;
  out.print("format: gzip stream\n");
  out.print("method: %u, flags: 0x%02x, OS: %u\n", header[2], header[3],
            header[9]);
  out.print("size: %llu bytes stored, %llu bytes decoded\n",
            static_cast<unsigned long long>(context.source->size()),
            static_cast<unsigned long long>(sink.bytes));
  out.checked("CRC-32 and length of each gzip member");
  return OK;
}

Status GzipHandler::cat(Context &context) {
  if (context.request.hasPath) {
    context.error = "a path is not supported for a gzip stream that does not "
                    "hold a cpio archive";
    return UNSUPPORTED;
  }

  SourceInput input(*context.source);

  if (!compress::decodeGzipStream(input, context.output.out, context.error))
    return FAILED;

  context.output.checked("CRC-32 and length of each gzip member (after the "
                         "data was written)");
  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createGzipHandler() {
  return std::unique_ptr<Handler>(new GzipHandler());
}

} // namespace handler
