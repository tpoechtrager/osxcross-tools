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

#include "common/formats/image/udif-checksum.h"

#include <algorithm>
#include <memory>

#include "common/base/util/bytes.h"
#include "common/base/util/ordered-pool.h"
#include "common/formats/compress/zlib.h"

namespace image {

namespace {

// The most bytes that one job reads.
const uint64_t PieceSize = 1u << 20;

// A range of the disk: either 'size' bytes to read or 'zeros' zero bytes.
struct Piece {
  uint64_t offset;
  size_t size;
  uint64_t zeros;
  uint32_t table;
};

class ReadJob : public util::OrderedJob {
public:
  ReadJob(const archive::Source &source, const Piece &piece)
      : source(source), piece(piece) {}

  void run() override {
    data.resize(piece.size);

    if (piece.size > 0)
      source.read(piece.offset, data.data(), piece.size, error);
  }

  const archive::Source &source;
  Piece piece;
  std::vector<uint8_t> data;
  std::string error;
};

// The ranges of the disk that count for the checksums, in pieces: the blocks
// that are not ignored, in the order of the sectors. A zero block is one
// piece, however large it is.
class Pieces {
public:
  explicit Pieces(const std::vector<UdifBlock> &blocks)
      : blocks(blocks), block(0), done(0) {}

  bool next(Piece &piece) {
    for (; block < blocks.size(); ++block, done = 0) {
      const UdifBlock &current = blocks[block];
      const uint64_t length = current.sectors * SectorSize;

      if (current.type == UDIF_IGNORE || done == length)
        continue;

      const bool zero = current.type == UDIF_ZERO;
      piece.offset = current.sector * SectorSize + done;
      piece.size =
          zero ? 0 : static_cast<size_t>(std::min(PieceSize, length - done));
      piece.zeros = zero ? length : 0;
      piece.table = current.table;
      done = zero ? length : done + piece.size;
      return true;
    }

    return false;
  }

private:
  const std::vector<UdifBlock> &blocks;
  size_t block;
  uint64_t done;
};

bool isSupported(const udif::Checksum &checksum, std::string &error) {
  if (checksum.type == 0 ||
      (checksum.type == udif::ChecksumCRC32 && checksum.bits == 32))
    return true;

  error = checksum.type != udif::ChecksumCRC32
              ? "the checksum type " + std::to_string(checksum.type) +
                    " is not supported"
              : "a CRC-32 of " + std::to_string(checksum.bits) +
                    " bits is not supported";
  return false;
}

// The CRC-32 of 'length' bytes of 'file' from 'offset'.
bool getForkChecksum(const archive::Source &file, uint64_t offset,
                     uint64_t length, uint32_t &checksum,
                     std::string &error) {
  std::vector<uint8_t> buffer(static_cast<size_t>(PieceSize));
  checksum = 0;

  while (length > 0) {
    const size_t size = static_cast<size_t>(std::min(PieceSize, length));

    if (!file.read(offset, buffer.data(), size, error))
      return false;

    checksum = compress::crc32(checksum, buffer.data(), size);
    offset += size;
    length -= size;
  }

  return true;
}

} // unnamed namespace

uint32_t getMasterChecksum(const std::vector<uint32_t> &tables) {
  std::vector<uint8_t> bytes;

  for (uint32_t checksum : tables)
    util::appendBE32(bytes, checksum);

  return compress::crc32(0, bytes.data(), bytes.size());
}

ChecksumResult verifyUdif(const archive::Source &file, const UdifImage &image,
                          unsigned threads, std::string &error) {
  const std::vector<UdifTable> &tables = image.tables();
  const udif::Checksum master = image.getMasterChecksum();
  const udif::Checksum data = image.getDataChecksum();
  // Whether something of the contents has a checksum. The one of the image
  // covers those of the tables only.
  bool any = data.type != 0;

  if (!isSupported(master, error) || !isSupported(data, error))
    return CHECKSUM_UNSUPPORTED;

  for (const UdifTable &table : tables) {
    if (!isSupported(table.checksum, error))
      return CHECKSUM_UNSUPPORTED;

    any = any || table.checksum.type != 0;
  }

  // Without one of the data fork, every table with blocks needs one.
  const char *missing = any ? nullptr : "the image has no checksum";

  if (data.type == 0 && !missing) {
    for (const UdifBlock &block : image.blocks()) {
      if (block.type != UDIF_IGNORE && tables[block.table].checksum.type == 0) {
        missing = "not all of the image has a checksum";
        break;
      }
    }
  }

  if (master.type != 0) {
    std::vector<uint32_t> values;

    for (const UdifTable &table : tables) {
      if (table.checksum.type != 0)
        values.push_back(table.checksum.value);
    }

    if (getMasterChecksum(values) != master.value)
      return CHECKSUM_INVALID;
  }

  if (data.type != 0) {
    uint32_t checksum = 0;

    if (!getForkChecksum(file, image.getDataForkOffset(),
                         image.getDataForkLength(), checksum, error))
      return CHECKSUM_UNREADABLE;

    if (checksum != data.value)
      return CHECKSUM_INVALID;
  }

  threads = std::max(threads, 1u);
  const size_t capacity = 2 * static_cast<size_t>(threads) + 2;
  util::OrderedPool pool(threads, capacity);

  if (pool.getThreadCount() == 0) {
    error = "cannot start a thread";
    return CHECKSUM_UNSUPPORTED;
  }

  std::vector<uint32_t> checksums(tables.size(), 0);
  Pieces pieces(image.blocks());
  size_t inPool = 0;
  Piece piece = Piece();
  bool more = true;

  for (;;) {
    while (more && inPool < capacity) {
      more = pieces.next(piece);

      if (more && pool.submit(std::unique_ptr<util::OrderedJob>(
                      new ReadJob(image, piece))))
        ++inPool;
    }

    if (inPool == 0)
      break;

    const std::unique_ptr<util::OrderedJob> result = pool.take();
    const ReadJob *job = static_cast<const ReadJob *>(result.get());
    --inPool;

    if (!job || !job->error.empty()) {
      error = job ? job->error : "cannot get a block";
      return !job || image.hasReadError() ? CHECKSUM_UNREADABLE
                                          : CHECKSUM_INVALID;
    }

    uint32_t &checksum = checksums[job->piece.table];
    checksum =
        job->piece.zeros > 0
            ? compress::crc32Zeros(checksum, job->piece.zeros)
            : compress::crc32(checksum, job->data.data(), job->piece.size);
  }

  for (size_t i = 0; i < tables.size(); ++i) {
    if (tables[i].checksum.type != 0 &&
        checksums[i] != tables[i].checksum.value)
      return CHECKSUM_INVALID;
  }

  if (missing) {
    error = missing;
    return CHECKSUM_MISSING;
  }

  return CHECKSUM_VALID;
}

} // namespace image
