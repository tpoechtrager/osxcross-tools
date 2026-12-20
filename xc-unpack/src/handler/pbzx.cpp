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
#include "handler/chunks.h"
#include "handler/cpio.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "handler/xip.h"

namespace handler {

namespace {

// A pbzx stream. If the decoded bytes are a cpio archive, ls, cat <path>
// and x read its entries as for an Xcode .xip (the cpio handler does it).
class PbzxHandler : public Handler {
public:
  PbzxHandler() : cpio(createCpioHandler(PBZX)) {}

  detect::Format format() const override { return detect::PBZX; }

  Status info(Context &context) override;
  Status list(Context &context) override;
  Status cat(Context &context) override;
  Status extract(Context &context) override;

protected:
  std::string hint(const char *command) const override {
    return std::string(command) == "ls" || std::string(command) == "x"
               ? "its content is not a cpio archive; 'cat' writes it to the "
                 "standard output"
               : std::string();
  }

private:
  // Whether the decoded stream starts with a cpio magic. False with the
  // reason in the context if it cannot be read.
  bool holdsCpio(Context &context, bool &cpioInside) const {
    uint8_t head[6];
    size_t count = 0;
    cpioInside = false;

    if (!pbzxHead(*context.source, head, sizeof(head), count, context.error))
      return false;

    cpioInside = count == sizeof(head) && detect::isCpioMagic(head);
    return true;
  }

  std::unique_ptr<Handler> cpio;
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
  bool cpioInside = false;

  if (holdsCpio(context, cpioInside))
    out.print("content: %s\n", cpioInside ? "a cpio archive (ls, cat <path> "
                                             "and x read its entries)"
                                           : "not a cpio archive");

  out.notChecked("the chunks (the xz integrity check of a chunk is checked "
                 "when 'cat' decodes it, if the chunk has one)");
  return OK;
}

Status PbzxHandler::list(Context &context) {
  bool cpioInside = false;

  if (!holdsCpio(context, cpioInside))
    return FAILED;

  return cpioInside ? cpio->list(context) : unsupported(context, "ls");
}

Status PbzxHandler::cat(Context &context) {
  if (context.request.hasPath) {
    bool cpioInside = false;

    if (!holdsCpio(context, cpioInside))
      return FAILED;

    if (cpioInside)
      return cpio->cat(context);

    context.error = "a path is not supported: the content of the pbzx stream "
                    "is not a cpio archive";
    return UNSUPPORTED;
  }

  if (!streamPbzx(context, *context.source))
    return FAILED;

  context.output.notChecked("the chunks (only the xz integrity check, if any)");
  return OK;
}

Status PbzxHandler::extract(Context &context) {
  bool cpioInside = false;

  if (!holdsCpio(context, cpioInside))
    return FAILED;

  return cpioInside ? cpio->extract(context) : unsupported(context, "x");
}

} // unnamed namespace

std::unique_ptr<Handler> createPbzxHandler() {
  return std::unique_ptr<Handler>(new PbzxHandler());
}

} // namespace handler
