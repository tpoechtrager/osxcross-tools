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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/archive/pbzx.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"

namespace archive {

bool listPbzxChunks(const Source &source, std::vector<PbzxChunk> &chunks,
                    std::string &error) {
  const uint64_t total = source.size();
  uint8_t header[16];
  chunks.clear();

  if (total < 12) {
    error = "too short for a pbzx stream";
    return false;
  }

  if (!source.read(0, header, 12, error))
    return false;

  const char kind = header[3];

  if (memcmp(header, "pbz", 3) != 0 ||
      (kind != 'x' && kind != 'e' && kind != 'z' && kind != '4' &&
       kind != 'b')) {
    error = "not a pbzx stream";
    return false;
  }

  uint64_t position = 12;
  uint64_t start = 0;

  while (position < total) {
    if (total - position < 16) {
      error = "a pbzx chunk header is cut off";
      chunks.clear();
      return false;
    }

    if (!source.read(position, header, 16, error)) {
      chunks.clear();
      return false;
    }

    PbzxChunk chunk;
    chunk.size = util::readBE64(header);
    chunk.storedSize = util::readBE64(header + 8);
    chunk.offset = position + 16;
    chunk.start = start;
    chunk.raw = chunk.size == chunk.storedSize;
    chunk.kind = static_cast<char>(kind);

    if (chunk.size == 0 || chunk.storedSize == 0 ||
        chunk.size > PbzxMaxChunkSize) {
      error = "invalid size of a pbzx chunk";
      chunks.clear();
      return false;
    }

    if (chunk.storedSize > total - chunk.offset) {
      error = "a pbzx chunk is cut off";
      chunks.clear();
      return false;
    }

    chunks.push_back(chunk);
    position = chunk.offset + chunk.storedSize;
    start += chunk.size;
  }

  return true;
}

bool decodePbzxChunk(const PbzxChunk &chunk, const uint8_t *stored,
                     uint8_t *out, std::string &error) {
  if (chunk.raw) {
    memcpy(out, stored, static_cast<size_t>(chunk.size));
    return true;
  }

  size_t written = 0;

  if (chunk.kind == 'z') {
    if (compress::decodeZlib(stored, static_cast<size_t>(chunk.storedSize),
                             out, static_cast<size_t>(chunk.size), written,
                             error) != compress::ZLIB_OK)
      return false;
  } else if (chunk.kind == 'e') {
    // One byte of room tells data that is too long from data that fits.
    std::vector<uint8_t> room(static_cast<size_t>(chunk.size) + 1);

    if (!compress::decodeLzfse(stored, static_cast<size_t>(chunk.storedSize),
                               room.data(), room.size(), written, error))
      return false;

    if (written == chunk.size)
      memcpy(out, room.data(), written);
  } else if (chunk.kind != 'x') {
    error = std::string("the compression of this stream (pbz") + chunk.kind +
            ", " + (chunk.kind == '4' ? "LZ4" : "LZBITMAP") +
            ") is not supported";
    return false;
  } else if (!compress::decodeXz(stored,
                                 static_cast<size_t>(chunk.storedSize), out,
                                 static_cast<size_t>(chunk.size), written,
                                 error)) {
    return false;
  }

  if (written != chunk.size) {
    error = "a pbzx chunk decodes to fewer bytes than its header says";
    return false;
  }

  return true;
}

} // namespace archive
