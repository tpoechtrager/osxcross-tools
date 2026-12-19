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

#include <vector>

#include "common/formats/archive/pbzx.h"
#include "handler/handler.h"
#include "handler/stream.h"

namespace handler {

namespace {

class PbzxHandler : public Handler {
public:
  detect::Format format() const override { return detect::PBZX; }

  Status info(Context &context) override;
  Status cat(Context &context) override;

protected:
  std::string hint(const char *command) const override {
    return std::string(command) == "ls" || std::string(command) == "x"
               ? "its content is a cpio archive; 'cat' writes it to the "
                 "standard output"
               : std::string();
  }
};

Status PbzxHandler::info(Context &context) {
  std::vector<archive::PbzxChunk> chunks;

  if (!archive::listPbzxChunks(*context.source, chunks, context.error))
    return FAILED;

  uint8_t flags[8];

  if (!context.source->read(4, flags, sizeof(flags), context.error))
    return FAILED;

  size_t raw = 0;
  uint64_t stored = 0, decoded = 0;

  for (const archive::PbzxChunk &chunk : chunks) {
    raw += chunk.raw ? 1 : 0;
    stored += chunk.storedSize;
    decoded += chunk.size;
  }

  uint64_t flagValue = 0;

  for (size_t i = 0; i < sizeof(flags); i++)
    flagValue = (flagValue << 8) | flags[i];

  io::Output &out = context.output;
  out.print("format: pbzx stream\n");
  out.print("flags: 0x%llx\n", static_cast<unsigned long long>(flagValue));
  out.print("chunks: %llu (%llu stored raw), %llu bytes stored, %llu bytes "
            "decoded\n",
            io::number(chunks.size()), io::number(raw), io::number(stored),
            io::number(decoded));
  out.notChecked("the chunks (the xz integrity check of a chunk is checked "
                 "when 'cat' decodes it, if the chunk has one)");
  return OK;
}

Status PbzxHandler::cat(Context &context) {
  if (context.request.hasPath) {
    context.error = "a path is not supported for pbzx streams; the content "
                    "is a cpio archive that 'cat' writes without a path";
    return UNSUPPORTED;
  }

  std::vector<archive::PbzxChunk> chunks;

  if (!archive::listPbzxChunks(*context.source, chunks, context.error))
    return FAILED;

  for (const archive::PbzxChunk &chunk : chunks) {
    std::vector<uint8_t> stored(static_cast<size_t>(chunk.storedSize));
    std::vector<uint8_t> decoded(static_cast<size_t>(chunk.size));

    if (!context.source->read(chunk.offset, stored.data(), stored.size(),
                              context.error) ||
        !archive::decodePbzxChunk(chunk, stored.data(), decoded.data(),
                                  context.error))
      return FAILED;

    if (!context.output.write(decoded.data(), decoded.size())) {
      context.error = "cannot write the output";
      return FAILED;
    }
  }

  context.output.notChecked("the chunks (only the xz integrity check, if any)");
  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createPbzxHandler() {
  return std::unique_ptr<Handler>(new PbzxHandler());
}

} // namespace handler
