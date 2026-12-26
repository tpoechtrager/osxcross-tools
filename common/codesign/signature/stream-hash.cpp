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

#include "common/codesign/signature/stream-hash.h"

#include <algorithm>
#include <cerrno>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/codesign/signature/code-directory.h"
#include "common/crypto/crypto.h"

namespace signature {

namespace {

// Hashes the pages of one request.
class PageHasher {
public:
  explicit PageHasher(const PageRequest &request)
      : type(request.hashType), pageSize(request.pageSize), filled(0),
        hasher(crypto::getBackend().createHasher(
            getHashAlgorithm(request.hashType))) {}

  void update(const uint8_t *data, size_t size) {
    while (size) {
      size_t count = size;

      if (pageSize && pageSize - filled < count)
        count = static_cast<size_t>(pageSize - filled);

      if (hasher)
        hasher->update(data, count);

      data += count;
      size -= count;
      filled += count;

      if (filled == pageSize)
        finish();
    }
  }

  // The hash of what was added since the last page.
  void finish() {
    util::Bytes digest;

    if (hasher) {
      digest.resize(crypto::getDigestSize(getHashAlgorithm(type)));
      hasher->finish(digest.data());
      digest.resize(getHashSize(type));
    }

    hashes.push_back(digest);
    filled = 0;
  }

  bool hasRest() const { return filled != 0; }

  std::vector<util::Bytes> hashes;

private:
  uint8_t type;
  uint64_t pageSize;
  uint64_t filled;
  std::unique_ptr<crypto::Hasher> hasher;
};

bool addData(const ReadFunction &read, uint64_t size,
             std::vector<PageHasher> &hashers) {
  util::Bytes buffer(
      static_cast<size_t>(std::min<uint64_t>(size, HashPieceSize)));

  for (uint64_t offset = 0; offset < size; offset += buffer.size()) {
    const size_t count = static_cast<size_t>(
        std::min<uint64_t>(size - offset, buffer.size()));

    if (!read(offset, buffer.data(), count))
      return false;

    for (PageHasher &hasher : hashers)
      hasher.update(buffer.data(), count);
  }

  return true;
}

} // unnamed namespace

bool hashPagesFrom(const ReadFunction &read, uint64_t codeLimit,
                   const std::vector<PageRequest> &requests,
                   std::vector<std::vector<util::Bytes>> &hashes) {
  std::vector<PageHasher> hashers;

  for (const PageRequest &request : requests)
    hashers.emplace_back(request);

  if (!addData(read, codeLimit, hashers))
    return false;

  hashes.clear();

  for (PageHasher &hasher : hashers) {
    if (hasher.hasRest())
      hasher.finish();

    hashes.push_back(std::move(hasher.hashes));
  }

  return true;
}

bool hashFile(const std::string &path, const std::vector<uint8_t> &types,
              std::vector<util::Bytes> &digests, std::string &error) {
  platform::FileInfo before, after;
  platform::FileReader reader;

  // The type comes first, as opening a FIFO would wait for a writer.
  if (!platform::getFileInfo(path, /*followLinks=*/true, before) ||
      before.type != platform::FILE_REGULAR || !reader.open(path)) {
    error = path + ": cannot read the file";
    return false;
  }

  std::vector<PageHasher> hashers;

  for (uint8_t type : types)
    hashers.emplace_back(PageRequest{type, 0});

  const ReadFunction read = [&](uint64_t offset, uint8_t *buffer,
                                size_t size) {
    size_t count;
    return reader.read(offset, buffer, size, count) && count == size;
  };

  if (!addData(read, reader.getSize(), hashers)) {
    error = path + ": cannot read the file";
    return false;
  }

  // A file of one piece is read in one call; checking again would cost time
  // for each of the many small files of a bundle.
  if (reader.getSize() > HashPieceSize &&
      (!platform::getFileInfo(path, /*followLinks=*/true, after) ||
       after.size != reader.getSize() ||
       after.modificationTime != before.modificationTime)) {
    error = path + ": the file changed while it was read";
    return false;
  }

  digests.clear();

  for (PageHasher &hasher : hashers) {
    hasher.finish();
    digests.push_back(std::move(hasher.hashes.front()));
  }

  return true;
}

} // namespace signature
