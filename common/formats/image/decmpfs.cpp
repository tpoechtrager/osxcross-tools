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

#include "common/formats/image/decmpfs.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"
#include "common/formats/compress/lzbitmap.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/lzvn.h"
#include "common/formats/compress/zlib.h"

namespace image {

namespace {

// The largest content of a file with data in the attribute (zlib expands by
// at most about 1000, and the attribute is at most 4 KiB).
const uint64_t MaxInlineContent = 16u << 20;
const uint32_t CompressedBlockSize = 65536;

enum Algorithm { STORED, ZLIB, LZVN, LZFSE, LZBITMAP };

// The algorithm of a decmpfs type of the compressed kinds.
Algorithm algorithmOf(uint32_t type) {
  if (type == 9 || type == 10)
    return STORED;

  if (type == 13 || type == 14)
    return LZBITMAP;

  return type == 7 || type == 8 ? LZVN : type == 11 || type == 12 ? LZFSE
                                                                   : ZLIB;
}

// A block of a compressed file. The data of types 9 and 10 is stored after
// 0xcc, the only byte that the kernel of macOS 27 reads. zlib data is stored
// (after the first byte) if that byte has 0x0f in its low bits. LZVN data is
// stored after 0x06, which a stream cannot start with (it would be the end of
// the stream). LZFSE data is stored after 0xff, as macOS 26 writes it, or
// 0x06; a stream starts with "bvx". LZBITMAP data is stored after 0xff; the
// kernel of macOS 27 reads no other first byte than that and the "ZBM" of a
// stream.
bool decodeBlock(Algorithm algorithm, const uint8_t *in, size_t inSize,
                 uint8_t *out, size_t outSize, std::string &error) {
  if (inSize == 0) {
    error = "empty compressed block";
    return false;
  }

  if (algorithm == STORED && in[0] != 0xcc) {
    error = "invalid stored block";
    return false;
  }

  if (algorithm == STORED || (algorithm == ZLIB && (in[0] & 0x0f) == 0x0f)) {
    if (inSize - 1 != outSize) {
      error = "stored block of the wrong size";
      return false;
    }

    memcpy(out, in + 1, outSize);
    return true;
  }

  if ((algorithm == LZVN && in[0] == 0x06) ||
      (algorithm == LZFSE && (in[0] == 0x06 || in[0] == 0xff)) ||
      (algorithm == LZBITMAP && in[0] == 0xff)) {
    if (inSize - 1 != outSize) {
      error = "stored block of the wrong size";
      return false;
    }

    memcpy(out, in + 1, outSize);
    return true;
  }

  size_t produced = 0;

  if (algorithm == LZVN || algorithm == LZBITMAP) {
    // Bytes after the end of a stream are ignored; macOS pads the LZBITMAP
    // blocks of the resource fork with zeros.
    if (!(algorithm == LZVN ? compress::decodeLzvn
                            : compress::decodeLzbitmap)(in, inSize, out,
                                                        outSize, produced,
                                                        error))
      return false;

    if (produced != outSize) {
      error = "compressed block of the wrong size";
      return false;
    }

    return true;
  }

  if (algorithm == LZFSE) {
    // One byte of room tells a stream that is too long from one that fits.
    std::vector<uint8_t> room(outSize + 1);

    if (!compress::decodeLzfse(in, inSize, room.data(), room.size(), produced,
                               error))
      return false;

    if (produced != outSize) {
      error = "compressed block of the wrong size";
      return false;
    }

    memcpy(out, room.data(), outSize);
    return true;
  }

  const compress::ZlibResult result =
      compress::decodeZlib(in, inSize, out, outSize, produced, error);

  if (result == compress::ZLIB_TOO_LARGE || (result == compress::ZLIB_OK &&
                                             produced != outSize)) {
    error = "compressed block of the wrong size";
    return false;
  }

  return result == compress::ZLIB_OK;
}

// The data of a file whose blocks are in the resource fork (decmpfs types 4,
// 8, 10 and 12). The blocks decode to 64 KiB each but the last. For type 4 the
// fork is a resource fork: a header whose first word is the offset of the
// block table, which has the number of blocks (little endian) and the offset
// (from the table) and size of each block. For types 8, 10 and 12 it is only a
// table of the offsets of the blocks (little endian, from the start of the
// fork) with one more offset than there are blocks, so that the size of a
// block is the difference of two offsets.
bool readCompressedFork(const VolumeEntry &entry, const ForkRead &readFork,
                        uint64_t offset, uint8_t *buffer, size_t size,
                        std::string &error) {
  const Algorithm algorithm = algorithmOf(entry.compression);
  const uint64_t expected =
      entry.size / CompressedBlockSize +
      (entry.size % CompressedBlockSize != 0);
  const uint64_t first = offset / CompressedBlockSize;
  const uint64_t last = (offset + size - 1) / CompressedBlockSize;
  // Where the offset and the size of block 'b' are.
  std::vector<uint64_t> starts, lengths;

  if (algorithm == ZLIB) {
    uint8_t head[16];

    if (!readFork(0, head, 16, error))
      return false;

    // The data part of the resource fork holds the length of the resource,
    // the block table and the blocks.
    const uint64_t dataAt = util::readBE32(head);
    const uint64_t dataEnd = dataAt + util::readBE32(head + 8);
    const uint64_t tableAt = dataAt + 4;
    const uint64_t tableSize = 4 + expected * 8;
    uint8_t countBytes[4];

    if (!readFork(tableAt, countBytes, 4, error))
      return false;

    if (util::readLE32(countBytes) != expected) {
      error = "the block table of a compressed file does not match its size";
      return false;
    }

    std::vector<uint8_t> table(static_cast<size_t>(last - first + 1) * 8);

    if (!readFork(tableAt + 4 + first * 8, table.data(), table.size(), error))
      return false;

    for (uint64_t b = first; b <= last; b++) {
      const uint8_t *row = table.data() + (b - first) * 8;
      const uint64_t at = util::readLE32(row);
      const uint64_t length = util::readLE32(row + 4);

      if (at < tableSize || tableAt + at + length > dataEnd) {
        error = "invalid compressed block";
        return false;
      }

      starts.push_back(tableAt + at);
      lengths.push_back(length);
    }
  } else {
    uint8_t firstOffset[4];

    if (!readFork(0, firstOffset, 4, error))
      return false;

    // The first offset is the size of the table.
    const uint64_t tableSize = (expected + 1) * 4;

    if (tableSize > UINT32_MAX || tableSize > entry.rsrcSize ||
        util::readLE32(firstOffset) != tableSize) {
      error = "the block table of a compressed file does not match its size";
      return false;
    }

    std::vector<uint8_t> table(static_cast<size_t>(last - first + 2) * 4);

    if (!readFork(first * 4, table.data(), table.size(), error))
      return false;

    for (uint64_t b = first; b <= last; b++) {
      const uint64_t from = util::readLE32(table.data() + (b - first) * 4);
      const uint64_t to = util::readLE32(table.data() + (b - first + 1) * 4);

      if (from < tableSize || to <= from || to > entry.rsrcSize) {
        error = "invalid compressed block";
        return false;
      }

      starts.push_back(from);
      lengths.push_back(to - from);
    }
  }

  std::vector<uint8_t> packed, plain;

  for (uint64_t b = first; b <= last; b++) {
    const uint64_t at = starts[static_cast<size_t>(b - first)];
    const uint64_t packedSize = lengths[static_cast<size_t>(b - first)];
    const uint64_t blockStart = b * CompressedBlockSize;
    const size_t plainSize = static_cast<size_t>(std::min<uint64_t>(
        CompressedBlockSize, entry.size - blockStart));

    if (packedSize > CompressedBlockSize * 2u) {
      error = "invalid compressed block";
      return false;
    }

    packed.resize(static_cast<size_t>(packedSize));
    plain.resize(plainSize);

    if (!readFork(at, packed.data(), packed.size(), error) ||
        !decodeBlock(algorithm, packed.data(), packed.size(), plain.data(),
                     plain.size(), error))
      return false;

    const uint64_t from = std::max<uint64_t>(offset, blockStart);
    const uint64_t to =
        std::min<uint64_t>(offset + size, blockStart + plainSize);
    memcpy(buffer + (from - offset), plain.data() + (from - blockStart),
           static_cast<size_t>(to - from));
  }

  return true;
}

} // unnamed namespace

bool parseDecmpfs(const std::vector<uint8_t> &attribute, VolumeEntry &entry,
                  std::string &error) {
  if (attribute.size() < 16 || memcmp(attribute.data(), "fpmc", 4) != 0) {
    entry.storage = VolumeEntry::UNSUPPORTED;
    entry.compression = 0;
    return true;
  }

  entry.compression = util::readLE32(attribute.data() + 4);
  entry.size = util::readLE64(attribute.data() + 8);

  if (entry.compression == 3 || entry.compression == 7 ||
      entry.compression == 9 || entry.compression == 11 ||
      entry.compression == 13) {
    if (entry.size > MaxInlineContent) {
      error = "implausible size of a file with its data in an attribute";
      return false;
    }

    entry.storage = VolumeEntry::COMPRESSED_ATTR;
    entry.inlineData.assign(attribute.begin() + 16, attribute.end());
  } else if (entry.compression == 4 || entry.compression == 8 ||
             entry.compression == 10 || entry.compression == 12 ||
             entry.compression == 14) {
    entry.storage = VolumeEntry::COMPRESSED_RSRC;
  } else {
    entry.storage = VolumeEntry::UNSUPPORTED;
  }

  return true;
}

bool readDecmpfs(const VolumeEntry &entry, const ForkRead &readFork,
                 uint64_t offset, uint8_t *buffer, size_t size,
                 std::string &error) {
  if (size == 0)
    return true;

  switch (entry.storage) {
  case VolumeEntry::COMPRESSED_ATTR: {
    std::vector<uint8_t> whole(static_cast<size_t>(entry.size));

    if (!decodeBlock(algorithmOf(entry.compression), entry.inlineData.data(),
                     entry.inlineData.size(), whole.data(), whole.size(),
                     error))
      return false;

    memcpy(buffer, whole.data() + offset, size);
    return true;
  }

  case VolumeEntry::COMPRESSED_RSRC:
    return readCompressedFork(entry, readFork, offset, buffer, size, error);

  default:
    break;
  }

  error = entry.compression == 0
              ? "a compressed file without its decmpfs attribute"
              : "unsupported HFS compression type " +
                    std::to_string(entry.compression);
  return false;
}

} // namespace image
