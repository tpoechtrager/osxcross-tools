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

#ifndef XC_UNPACK_HANDLER_STREAM_H
#define XC_UNPACK_HANDLER_STREAM_H

// Helpers for the handlers: reading a source in order, writing a range of
// it, and the SHA-1 of a range.

#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/sink.h"
#include "detect/detect.h"

namespace handler {

// The piece size of the reads (1 MiB).
const size_t PieceSize = 1u << 20;

// Reads a source from the start to its end, for decodeGzipStream().
class SourceInput : public compress::GzipInput {
public:
  explicit SourceInput(const archive::Source &source)
      : source(source), position(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override;

private:
  const archive::Source &source;
  uint64_t position;
};

// Decodes the whole gzip, xz or bzip2 stream in 'source' to 'sink'.
bool decodeCompressed(detect::Compression compression,
                      const archive::Source &source, compress::Sink &sink,
                      std::string &error);

// What the decoder checks, for the "checked:" line ("CRC-32 and length of
// each gzip member").
const char *compressionChecks(detect::Compression compression);

// "gzip", "xz" or "bzip2".
const char *compressionName(detect::Compression compression);

// Writes the bytes [offset, offset + size) of the source to the sink. False,
// with a reason, if reading or writing fails.
bool copyRange(const archive::Source &source, uint64_t offset, uint64_t size,
               compress::Sink &sink, std::string &error);

// The digest of the bytes as lower case hexadecimal text.
bool hashRange(const archive::Source &source, uint64_t offset, uint64_t size,
               bool sha256, std::string &digest, std::string &error);

} // namespace handler

#endif // XC_UNPACK_HANDLER_STREAM_H
