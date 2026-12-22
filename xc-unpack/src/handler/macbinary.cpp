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

#include "common/base/util/text.h"
#include "common/formats/archive/range.h"
#include "common/formats/archive/macbinary.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "listing/listing.h"

namespace handler {

namespace {

class MacBinaryHandler : public Handler {
public:
  detect::Format format() const override { return detect::MACBINARY; }

  Status info(Context &context) override;
  Status list(Context &context) override { return inner(context, LIST); }
  Status cat(Context &context) override;
  Status dump(Context &context) override { return inner(context, DUMP); }
  Status bench(Context &context) override { return inner(context, BENCH); }
  Status rsrc(Context &context) override { return inner(context, RSRC); }
  Status extract(Context &context) override {
    return inner(context, EXTRACT);
  }

private:
  enum Command { LIST, CAT, DUMP, BENCH, RSRC, EXTRACT };

  // Runs the command of the UDIF image in the data fork.
  static Status inner(Context &context, Command command);
};

Status MacBinaryHandler::inner(Context &context, Command command) {
  uint64_t offset = 0, length = 0;

  if (!archive::findMacBinaryDataFork(*context.source, offset, length)) {
    context.error = "the data fork is not inside the file";
    return FAILED;
  }

  const archive::SliceSource fork(*context.source, offset, length);
  Context nested(fork, context.request, context.output);
  nested.progress = context.progress;
  std::unique_ptr<Handler> udif = createHandler(detect::UDIF);
  Status status = OK;

  switch (command) {
  case LIST:
    status = udif->list(nested);
    break;
  case CAT:
    status = udif->cat(nested);
    break;
  case DUMP:
    status = udif->dump(nested);
    break;
  case BENCH:
    status = udif->bench(nested);
    break;
  case EXTRACT:
    status = udif->extract(nested);
    break;
  default:
    status = udif->rsrc(nested);
    break;
  }

  context.unsupportedCompression = nested.unsupportedCompression;
  context.error = nested.error;
  context.summary = nested.summary;
  context.note = nested.note;
  return status;
}

Status MacBinaryHandler::info(Context &context) {
  archive::MacBinaryHeader header;

  if (!archive::readMacBinaryHeader(*context.source, header)) {
    context.error = "not a valid MacBinary header";
    return FAILED;
  }

  uint64_t offset = 0, length = 0;
  const bool inside =
      archive::findMacBinaryDataFork(*context.source, offset, length);
  io::Output &out = context.output;
  out.print("format: MacBinary file (version %u%s)\n", header.version,
            header.hasSignature ? ", with the mBIN signature" : "");
  out.print("name: %s\n", util::escape(header.name).c_str());
  out.print("type: '%s', creator: '%s', Finder flags: 0x%04x\n",
            util::escape(header.type).c_str(),
            util::escape(header.creator).c_str(), header.finderFlags);
  out.print("data fork: %llu bytes at 128%s\n",
            static_cast<unsigned long long>(header.dataLength),
            inside ? "" : " (not inside the file)");
  out.print("resource fork: %llu bytes\n",
            static_cast<unsigned long long>(header.resourceLength));
  out.print("created: %lld, modified: %lld (Unix time)\n",
            static_cast<long long>(header.created) -
                archive::MacBinaryEpochOffset,
            static_cast<long long>(header.modified) -
                archive::MacBinaryEpochOffset);
  out.checked("the CRC-16 of the header");
  out.notChecked("the resource fork and the contents of the data fork");
  return OK;
}

Status MacBinaryHandler::cat(Context &context) {
  if (context.request.hasPath)
    return inner(context, CAT);

  uint64_t offset = 0, length = 0;

  if (!archive::findMacBinaryDataFork(*context.source, offset, length)) {
    context.error = "the data fork is not inside the file";
    return FAILED;
  }

  return archive::copyRange(*context.source, offset, length,
                            context.output.out, context.error)
             ? OK
             : FAILED;
}

} // unnamed namespace

std::unique_ptr<Handler> createMacBinaryHandler() {
  return std::unique_ptr<Handler>(new MacBinaryHandler());
}

} // namespace handler
