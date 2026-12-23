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

#include "common/formats/archive/aea.h"
#include "handler/aar-session.h"
#include "handler/chunks.h"

namespace handler {

namespace {

// Decodes a segment, described as a chunk, and checks its SHA-256 unless
// 'verify' is false. Called by several threads at once.
class SegmentDecoder : public archive::ChunkDecoder {
public:
  SegmentDecoder(const std::vector<archive::AeaSegment> &segments, bool verify)
      : segments(segments), verify(verify) {}

  bool decode(const archive::PbzxChunk &chunk, const uint8_t *stored,
              uint8_t *out, std::string &error) const override {
    // The chunk's offset in the file names its segment.
    const size_t index = static_cast<size_t>(
        std::lower_bound(
            segments.begin(), segments.end(), chunk.offset,
            [](const archive::AeaSegment &segment, uint64_t offset) {
              return segment.offset < offset;
            }) -
        segments.begin());

    if (index >= segments.size() || segments[index].offset != chunk.offset) {
      error = "internal error: no segment at this offset";
      return false;
    }

    return archive::decodeAeaSegment(segments[index], stored, out, verify,
                                     error);
  }

private:
  const std::vector<archive::AeaSegment> &segments;
  bool verify;
};

// The segments as chunks for decodeInOrder(); SegmentDecoder finds a
// segment by its offset.
std::vector<archive::PbzxChunk>
segmentChunks(const std::vector<archive::AeaSegment> &segments) {
  std::vector<archive::PbzxChunk> chunks;

  for (const archive::AeaSegment &segment : segments) {
    archive::PbzxChunk chunk;
    chunk.offset = segment.offset;
    chunk.storedSize = segment.storedSize;
    chunk.size = segment.size;
    chunk.start = segment.start;
    chunk.raw = segment.raw;
    chunks.push_back(chunk);
  }

  return chunks;
}

class AeaHandler : public Handler {
public:
  detect::Format format() const override { return detect::AEA; }

  Status info(Context &context) override;
  Status bench(Context &context) override;
  Status list(Context &context) override { return run(context, LIST); }
  Status cat(Context &context) override {
    return run(context, context.request.hasPath ? CAT : PAYLOAD);
  }
  Status extract(Context &context) override {
    ExtractSession extraction(context);

    return run(context, EXTRACT, &extraction);
  }

private:
  enum Mode { LIST, CAT, PAYLOAD, EXTRACT };

  static Status run(Context &context, Mode mode,
                    ExtractSession *extraction = nullptr);
};

// Keep the segment table checked here for the decoder.
Status readHeaders(Context &context, archive::AeaInfo &info,
                   std::vector<archive::AeaSegment> &segments) {
  std::string signature;
  const bool check = context.request.verifySignature;

  if (!archive::listAeaSegments(*context.source, info, segments,
                                context.error, check ? &signature : nullptr))
    return info.unsupportedCompression ? UNSUPPORTED : FAILED;

  if (check) {
    context.output.checked(signature);
    context.output.checked("the root and cluster header MACs");
    context.output.notChecked("revocation of the signer");
  }

  return OK;
}

// Decodes the segments in order and gives them to the Apple Archive reader
// (or to the output for the payload) until the reader is done.
Status AeaHandler::run(Context &context, Mode mode,
                       ExtractSession *extraction) {
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;

  const Status status = readHeaders(context, info, segments);

  if (status != OK)
    return status;

  if (extraction && !extraction->open())
    return FAILED;

  std::unique_ptr<AarSession> session;

  if (mode != PAYLOAD)
    session.reset(new AarSession(
        context,
        mode == LIST ? AarSession::LIST
                     : mode == CAT ? AarSession::CAT : AarSession::EXTRACT,
        extraction));

  const std::vector<archive::PbzxChunk> chunks = segmentChunks(segments);
  const SegmentDecoder decoder(segments, context.request.verify);
  const bool decoded = decodeInOrder(
      *context.source, chunks, &decoder, context.request.jobs,
      [&](const std::vector<uint8_t> &data, std::string &error) {
        if (session) {
          if (!session->feed(data.data(), data.size())) {
            error = context.error.empty() ? "cannot read the archive"
                                          : context.error;
            return false;
          }

          // The reader has what it needs (cat of one entry).
          return !session->done();
        }

        if (!context.output.write(data.data(), data.size())) {
          error = "cannot write the output";
          return false;
        }

        return true;
      },
      context.error);

  if (!decoded)
    return FAILED;

  if (context.request.verifySignature)
    context.output.checked("MAC and SHA-256 of each decoded segment");
  else if (context.request.verify)
    context.output.checked("SHA-256 of each segment that was decoded (it "
                           "finds damage but does not authenticate)");
  else
    context.output.notChecked("SHA-256 of the segments (--no-verify)");

  if (!context.request.verifySignature)
    context.output.notChecked("the MACs and the signature");

  return session ? session->finish(*context.source, chunks, &decoder) : OK;
}

// The SHA-256 of the segments is checked as in cat, unless --no-verify.
Status AeaHandler::bench(Context &context) {
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;

  const Status status = readHeaders(context, info, segments);

  if (status != OK)
    return status;

  const SegmentDecoder decoder(segments, context.request.verify);
  return benchChunks(context, *context.source, segmentChunks(segments),
                     &decoder);
}

Status AeaHandler::info(Context &context) {
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;

  const Status status = readHeaders(context, info, segments);

  if (status != OK)
    return status;

  size_t raw = 0;
  uint64_t stored = 0;

  for (const archive::AeaSegment &segment : segments) {
    raw += segment.raw ? 1 : 0;
    stored += segment.storedSize;
  }

  io::Output &out = context.output;
  out.print("format: Apple Encrypted Archive\n");
  out.print("profile: 0 (signed, not encrypted; %s, SHA-256)\n",
            info.compression == archive::AeaCompressionXz ? "xz" :
            info.compression == archive::AeaCompressionZlib ? "zlib" :
                                                              "LZFSE");
  out.print("segments: %llu (%llu stored raw) of %u bytes, %u per cluster\n",
            io::number(segments.size()), io::number(raw), info.segmentSize,
            info.segmentsPerCluster);
  out.print("payload: %llu bytes after decoding, %llu bytes of segments, "
            "file %llu bytes\n",
            static_cast<unsigned long long>(info.payloadSize),
            static_cast<unsigned long long>(stored),
            static_cast<unsigned long long>(info.containerSize));
  if (!context.request.verifySignature)
    out.print("signature: present, not verified\n");

  out.checked("the structure of the headers and tables of all clusters");
  out.notChecked("the MACs and SHA-256 of the segments");

  if (!context.request.verifySignature)
    out.notChecked("the header MACs and the signature");

  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createAeaHandler() {
  return std::unique_ptr<Handler>(new AeaHandler());
}

} // namespace handler
