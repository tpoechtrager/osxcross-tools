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

#include <cstring>
#include <vector>

#include "common/formats/archive/pbzx.h"
#include "common/formats/compress/lzfse.h"
#include "handler/aar-session.h"
#include "handler/chunks.h"
#include "handler/cpio.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "handler/xip.h"

namespace handler {

namespace {

// A pbzx stream, or a stream of another compression with the same layout
// (pbze, pbzz, pbz4, pbzb). If the decoded bytes are a cpio archive, ls, cat
// <path> and x read its entries as for an Xcode .xip (the cpio handler does
// it). If they are an Apple Archive stream (what "aa archive -a <algorithm>"
// writes), they are read as that.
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
               ? "its content is neither a cpio archive nor an Apple Archive "
                 "stream; 'cat' writes it to the standard output"
               : std::string();
  }

private:
  enum Content { CPIO, ODC, APPLE_ARCHIVE, OTHER };

  // What the decoded stream is, by its first bytes. False with the reason in
  // the context if it cannot be read.
  bool classify(Context &context, Content &content) const {
    uint8_t head[6];
    size_t count = 0;
    content = OTHER;

    if (!pbzxHead(*context.source, head, sizeof(head), count,
                  context.error, context.unsupportedCompression))
      return false;

    if (count == sizeof(head) && detect::isCpioMagic(head))
      content = memcmp(head, "070707", sizeof(head)) == 0 ? ODC : CPIO;
    else if (count >= 4 && memcmp(head, "AA01", 4) == 0)
      content = APPLE_ARCHIVE;

    return true;
  }

  // ls, cat <path> and x of an Apple Archive stream: the chunks are decoded
  // in order and fed to the reader.
  static Status runArchive(Context &context, AarSession::Mode mode,
                           ExtractSession *extraction);

  std::unique_ptr<Handler> cpio;
};

Status PbzxHandler::runArchive(Context &context, AarSession::Mode mode,
                               ExtractSession *extraction) {
  std::vector<archive::PbzxChunk> chunks;

  if (!archive::listPbzxChunks(*context.source, chunks, context.error))
    return FAILED;

  AarSession session(context, mode, extraction);

  if (!decodeInOrder(
          *context.source, chunks, nullptr, context.request.jobs,
          [&](const std::vector<uint8_t> &data, std::string &error) {
            if (!session.feed(data.data(), data.size())) {
              error = context.error.empty() ? "cannot read the archive"
                                            : context.error;
              return false;
            }

            return !session.done();
          },
          context.error))
    return FAILED;

  context.output.notChecked("the chunks (only the integrity check of the "
                            "compression, if any)");
  return session.finish(*context.source, chunks, nullptr);
}

const char *kindName(char kind) {
  switch (kind) {
  case 'e':
    return "LZFSE";
  case 'z':
    return "zlib";
  case '4':
    return "LZ4";
  case 'b':
    return "LZBITMAP";
  default:
    return "xz";
  }
}

Status PbzxHandler::info(Context &context) {
  std::vector<archive::PbzxChunk> chunks;

  if (!archive::listPbzxChunks(*context.source, chunks, context.error))
    return FAILED;

  uint8_t flags[9];

  if (!context.source->read(3, flags, sizeof(flags), context.error))
    return FAILED;

  size_t raw = 0;
  uint64_t stored = 0, decoded = 0;

  for (const archive::PbzxChunk &chunk : chunks) {
    raw += chunk.raw ? 1 : 0;
    stored += chunk.storedSize;
    decoded += chunk.size;
  }

  uint64_t flagValue = 0;

  for (size_t i = 1; i < sizeof(flags); i++)
    flagValue = (flagValue << 8) | flags[i];

  io::Output &out = context.output;
  const char kind = static_cast<char>(flags[0]);
  out.print("format: pbz%c stream (%s chunks)\n", kind, kindName(kind));
  out.print("flags: 0x%llx\n", static_cast<unsigned long long>(flagValue));
  out.print("chunks: %llu (%llu stored raw), %llu bytes stored, %llu bytes "
            "decoded\n",
            io::number(chunks.size()), io::number(raw), io::number(stored),
            io::number(decoded));
  Content content = OTHER;

  if (classify(context, content))
    out.print("content: %s\n",
              (content == CPIO || content == ODC)
                  ? "a cpio archive (ls, cat <path> and x read its entries)"
                  : content == APPLE_ARCHIVE
                        ? "an Apple Archive stream (ls, cat <path> and x read "
                          "its entries)"
                        : "neither a cpio archive nor an Apple Archive "
                          "stream");
  else
    out.print("content: cannot be read (%s)\n", context.error.c_str());

  out.notChecked("the chunks (the integrity check of the compression of a "
                 "chunk is checked when 'cat' decodes it, if there is one)");
  return OK;
}

Status PbzxHandler::list(Context &context) {
  Content content = OTHER;

  if (!classify(context, content))
    return FAILED;

  if (content == APPLE_ARCHIVE)
    return runArchive(context, AarSession::LIST, nullptr);

  return content == CPIO || content == ODC ? cpio->list(context)
                                           : unsupported(context, "ls");
}

Status PbzxHandler::cat(Context &context) {
  if (context.request.hasPath) {
    Content content = OTHER;

    if (!classify(context, content))
      return FAILED;

    if (content == CPIO || content == ODC)
      return cpio->cat(context);

    if (content == APPLE_ARCHIVE)
      return runArchive(context, AarSession::CAT, nullptr);

    context.error = "a path is not supported: the content of the pbzx stream "
                    "is neither a cpio archive nor an Apple Archive stream";
    return UNSUPPORTED;
  }

  if (!streamPbzx(context, *context.source))
    return FAILED;

  context.output.notChecked("the chunks (only the integrity check of the "
                            "compression, if any)");
  return OK;
}

Status PbzxHandler::extract(Context &context) {
  Content content = OTHER;

  if (!classify(context, content))
    return FAILED;

  if (content == APPLE_ARCHIVE) {
    ExtractSession extraction(context);

    if (!extraction.open())
      return FAILED;

    return runArchive(context, AarSession::EXTRACT, &extraction);
  }

  // Only odc uses the single-pass Xcode placeholder rule. In newc the
  // carrier can follow a selected link, so find it in a first pass.
  if (content == ODC)
    return pbzxExtract(context);

  return content == CPIO ? cpio->extract(context) : unsupported(context, "x");
}

} // unnamed namespace

std::unique_ptr<Handler> createPbzxHandler() {
  return std::unique_ptr<Handler>(new PbzxHandler());
}

} // namespace handler
