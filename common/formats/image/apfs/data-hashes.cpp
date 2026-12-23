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

#include "common/formats/image/apfs/data-hashes.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace image {
namespace apfs {

namespace {

class Checker {
public:
  Checker(const DataHashes &hashes, uint64_t dataSize, bool stored,
          const DataRead &read)
      : hashes(hashes), dataSize(dataSize), stored(stored), read(read),
        hasher(crypto::getBackend().createHasher(hashes.algorithm)),
        digest(crypto::getDigestSize(hashes.algorithm)) {}

  // Where the data of a range ends.
  uint64_t endOf(size_t index) const {
    const DataHashes::Range &range = hashes.ranges[index];
    return std::min(range.start + range.size, dataSize);
  }

  // 'data' is that of the whole range up to endOf().
  bool check(size_t index, const uint8_t *data, std::string &error) {
    const DataHashes::Range &range = hashes.ranges[index];
    const uint64_t end = endOf(index);
    hasher->update(data, static_cast<size_t>(end - range.start));

    if (range.start + range.size > end) {
      padding.assign(static_cast<size_t>(range.start + range.size - end), 0);

      if (stored && !read(end, padding.data(), padding.size(), error))
        return false;

      hasher->update(padding.data(), padding.size());
    }

    hasher->finish(digest.data());

    if (memcmp(digest.data(), &hashes.digests[index * digest.size()],
               digest.size()) != 0) {
      error = "the data at offset " + std::to_string(range.start) +
              " does not match its hash";
      return false;
    }

    return true;
  }

private:
  const DataHashes &hashes;
  uint64_t dataSize;
  bool stored;
  const DataRead &read;
  std::unique_ptr<crypto::Hasher> hasher;
  std::vector<uint8_t> digest;
  std::vector<uint8_t> padding;
};

} // unnamed namespace

bool readHashed(const DataHashes &hashes, uint64_t dataSize, bool stored,
                const DataRead &read, uint64_t offset, uint8_t *buffer,
                size_t size, std::string &error) {
  const std::vector<DataHashes::Range> &ranges = hashes.ranges;
  const uint64_t end = offset + size;
  Checker checker(hashes, dataSize, stored, read);
  std::vector<uint8_t> whole;
  // The first range that ends behind the offset.
  size_t index = static_cast<size_t>(
      std::upper_bound(ranges.begin(), ranges.end(), offset,
                       [](uint64_t value, const DataHashes::Range &range) {
                         return value < range.start + range.size;
                       }) -
      ranges.begin());

  while (offset < end) {
    if (index == ranges.size() || ranges[index].start > offset) {
      error = "the data at offset " + std::to_string(offset) + " has no hash";
      return false;
    }

    const uint64_t start = ranges[index].start;

    if (start < offset || checker.endOf(index) > end) {
      // Only a part of the range is wanted.
      const uint64_t dataEnd = checker.endOf(index);
      whole.resize(static_cast<size_t>(dataEnd - start));

      if (!read(start, whole.data(), whole.size(), error) ||
          !checker.check(index, whole.data(), error))
        return false;

      const size_t part =
          static_cast<size_t>(std::min(end, dataEnd) - offset);
      memcpy(buffer, &whole[static_cast<size_t>(offset - start)], part);
      buffer += part;
      offset += part;
      index++;
      continue;
    }

    // Whole ranges that follow each other are read at once.
    size_t last = index;

    while (last + 1 < ranges.size() &&
           ranges[last + 1].start == checker.endOf(last) &&
           ranges[last + 1].start < end && checker.endOf(last + 1) <= end)
      last++;

    const uint64_t runEnd = checker.endOf(last);

    if (!read(start, buffer, static_cast<size_t>(runEnd - start), error))
      return false;

    for (; index <= last; index++) {
      if (!checker.check(index, buffer + (ranges[index].start - start), error))
        return false;
    }

    buffer += runEnd - start;
    offset = runEnd;
  }

  return true;
}

} // namespace apfs
} // namespace image
