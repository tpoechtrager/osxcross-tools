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

#include "common/formats/archive/aea.h"
#include "handler/aar-session.h"

namespace handler {

namespace {

class AeaHandler : public Handler {
public:
  detect::Format format() const override { return detect::AEA; }

  Status info(Context &context) override;
  Status list(Context &context) override { return run(context, LIST); }
  Status cat(Context &context) override {
    return run(context, context.request.hasPath ? CAT : PAYLOAD);
  }
  Status extract(Context &context) override {
    ExtractSession extraction(context);

    if (!extraction.open())
      return FAILED;

    return run(context, EXTRACT, &extraction);
  }

private:
  enum Mode { LIST, CAT, PAYLOAD, EXTRACT };

  static Status run(Context &context, Mode mode,
                    ExtractSession *extraction = nullptr);
};

// Decodes the segments in order and gives them to the Apple Archive reader
// (or to the output for the payload) until the reader is done.
Status AeaHandler::run(Context &context, Mode mode,
                       ExtractSession *extraction) {
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;

  if (!archive::listAeaSegments(*context.source, info, segments,
                                context.error))
    return FAILED;

  std::unique_ptr<AarSession> session;

  if (mode != PAYLOAD)
    session.reset(new AarSession(
        context,
        mode == LIST ? AarSession::LIST
                     : mode == CAT ? AarSession::CAT : AarSession::EXTRACT,
        extraction));

  for (const archive::AeaSegment &segment : segments) {
    if (session && session->done())
      break;

    std::vector<uint8_t> stored(static_cast<size_t>(segment.storedSize));
    std::vector<uint8_t> decoded(static_cast<size_t>(segment.size));

    if (!context.source->read(segment.offset, stored.data(), stored.size(),
                              context.error) ||
        !archive::decodeAeaSegment(segment, stored.data(), decoded.data(),
                                   context.request.verify, context.error))
      return FAILED;

    if (session) {
      if (!session->feed(decoded.data(), decoded.size()))
        return FAILED;
    } else if (!context.output.write(decoded.data(), decoded.size())) {
      context.error = "cannot write the output";
      return FAILED;
    }
  }

  if (context.request.verify)
    context.output.checked("SHA-256 of each segment that was decoded (it "
                           "finds damage but does not authenticate)");
  else
    context.output.notChecked("SHA-256 of the segments (--no-verify)");

  context.output.notChecked("the MACs and the signature (they need keys)");
  return session ? session->finish() : OK;
}

Status AeaHandler::info(Context &context) {
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;

  if (!archive::listAeaSegments(*context.source, info, segments,
                                context.error))
    return FAILED;

  size_t raw = 0;
  uint64_t stored = 0;

  for (const archive::AeaSegment &segment : segments) {
    raw += segment.raw ? 1 : 0;
    stored += segment.storedSize;
  }

  io::Output &out = context.output;
  out.print("format: Apple Encrypted Archive\n");
  out.print("profile: 0 (signed, not encrypted; xz, SHA-256)\n");
  out.print("segments: %llu (%llu stored raw) of %u bytes, %u per cluster\n",
            io::number(segments.size()), io::number(raw), info.segmentSize,
            info.segmentsPerCluster);
  out.print("payload: %llu bytes after decoding, %llu bytes of segments, "
            "file %llu bytes\n",
            static_cast<unsigned long long>(info.payloadSize),
            static_cast<unsigned long long>(stored),
            static_cast<unsigned long long>(info.containerSize));
  out.print("signature: present, not verified\n");
  out.checked("the structure of the headers and tables of all clusters");
  out.notChecked("SHA-256 of the segments (checked when ls or cat decodes "
                 "them)");
  out.notChecked("the MACs and the signature (they need keys)");
  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createAeaHandler() {
  return std::unique_ptr<Handler>(new AeaHandler());
}

} // namespace handler
