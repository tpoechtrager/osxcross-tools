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

#include "handler/stream.h"

#include <algorithm>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/xz.h"

namespace handler {

bool SourceInput::read(uint8_t *buffer, size_t capacity, size_t &count,
                       std::string &error) {
  count = static_cast<size_t>(
      std::min<uint64_t>(capacity, source.size() - position));

  if (!source.read(position, buffer, count, error))
    return false;

  position += count;
  return true;
}

bool decodeCompressed(detect::Compression compression,
                      const archive::Source &source, compress::Sink &sink,
                      std::string &error) {
  SourceInput input(source);

  switch (compression) {
  case detect::COMPRESSION_XZ:
    return compress::decodeXzStream(input, sink, error);
  case detect::COMPRESSION_BZIP2:
    return compress::decodeBzip2Stream(input, sink, error);
  default:
    return compress::decodeGzipStream(input, sink, error);
  }
}

const char *compressionChecks(detect::Compression compression) {
  switch (compression) {
  case detect::COMPRESSION_XZ:
    return "the integrity check of each xz block (CRC-32, CRC-64 or "
           "SHA-256, if the stream has one)";
  case detect::COMPRESSION_BZIP2:
    return "CRC-32 of each bzip2 block and of the stream";
  default:
    return "CRC-32 and length of each gzip member";
  }
}

const char *compressionName(detect::Compression compression) {
  return compression == detect::COMPRESSION_XZ      ? "xz"
         : compression == detect::COMPRESSION_BZIP2 ? "bzip2"
                                                    : "gzip";
}

} // namespace handler
