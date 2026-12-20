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

// A gzip, xz or bzip2 stream that does not hold a cpio archive: info and the
// decoded stream.
class CompressedHandler : public Handler {
public:
  explicit CompressedHandler(detect::Format format) : kind(format) {}

  detect::Format format() const override { return kind; }

  Status info(Context &context) override;
  Status cat(Context &context) override;

protected:
  std::string hint(const char *command) const override {
    return std::string(command) == "ls" || std::string(command) == "x"
               ? "the content is not a cpio archive; 'cat' writes the "
                 "decoded stream"
               : std::string();
  }

private:
  detect::Compression compression() const {
    return kind == detect::XZ      ? detect::COMPRESSION_XZ
           : kind == detect::BZIP2 ? detect::COMPRESSION_BZIP2
                                   : detect::COMPRESSION_GZIP;
  }

  detect::Format kind;
};

const char *xzCheckName(unsigned id) {
  switch (id) {
  case 0:
    return "none";
  case 1:
    return "CRC-32";
  case 4:
    return "CRC-64";
  case 10:
    return "SHA-256";
  default:
    return "unknown";
  }
}

Status CompressedHandler::info(Context &context) {
  uint8_t header[12];
  const size_t headerSize = compression() == detect::COMPRESSION_GZIP ? 10
                            : compression() == detect::COMPRESSION_XZ ? 12
                                                                      : 4;

  if (context.source->size() < headerSize ||
      !context.source->read(0, header, headerSize, context.error)) {
    if (context.error.empty())
      context.error = std::string("too short for a ") +
                      compressionName(compression()) + " stream";

    return FAILED;
  }

  CountingSink sink;

  if (!decodeCompressed(compression(), *context.source, sink, context.error))
    return FAILED;

  io::Output &out = context.output;
  out.print("format: %s stream\n", compressionName(compression()));

  if (compression() == detect::COMPRESSION_GZIP)
    out.print("method: %u, flags: 0x%02x, OS: %u\n", header[2], header[3],
              header[9]);
  else if (compression() == detect::COMPRESSION_XZ)
    out.print("check: %s\n", xzCheckName(header[7] & 15u));
  else
    out.print("block size: %c00 kB\n", header[3]);

  out.print("size: %llu bytes stored, %llu bytes decoded\n",
            static_cast<unsigned long long>(context.source->size()),
            static_cast<unsigned long long>(sink.bytes));
  out.checked(compressionChecks(compression()));
  return OK;
}

Status CompressedHandler::cat(Context &context) {
  if (context.request.hasPath) {
    context.error = std::string("a path is not supported: this ") +
                    compressionName(compression()) +
                    " stream does not hold a cpio archive";
    return UNSUPPORTED;
  }

  if (!decodeCompressed(compression(), *context.source, context.output.out,
                        context.error))
    return FAILED;

  context.output.checked(std::string(compressionChecks(compression())) +
                         " (after the data was written)");
  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createCompressedHandler(detect::Format format) {
  return std::unique_ptr<Handler>(new CompressedHandler(format));
}

} // namespace handler
