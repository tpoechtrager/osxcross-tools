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

#include "common/formats/image/partitions.h"

#include <algorithm>
#include <cstring>

namespace image {

namespace {

const size_t MaxEntries = 4096;

uint16_t be16(const uint8_t *p) {
  return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

uint32_t be32(const uint8_t *p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

uint32_t le32(const uint8_t *p) {
  return (static_cast<uint32_t>(p[3]) << 24) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[1]) << 8) | p[0];
}

uint64_t le64(const uint8_t *p) {
  return (static_cast<uint64_t>(le32(p + 4)) << 32) | le32(p);
}

// A text field that ends at the first zero byte.
std::string cString(const uint8_t *p, size_t size) {
  size_t length = 0;

  while (length < size && p[length] != 0)
    length++;

  return std::string(reinterpret_cast<const char *>(p), length);
}

// Appends a UTF-16LE name as UTF-8; unpaired surrogates become U+FFFD.
std::string utf16Name(const uint8_t *p, size_t units) {
  std::string out;

  for (size_t i = 0; i < units; i++) {
    uint32_t c = static_cast<uint32_t>(p[2 * i]) | (p[2 * i + 1] << 8);

    if (c == 0)
      break;

    if (c >= 0xd800 && c < 0xdc00 && i + 1 < units) {
      const uint32_t low = static_cast<uint32_t>(p[2 * i + 2]) |
                           (p[2 * i + 3] << 8);

      if (low >= 0xdc00 && low < 0xe000) {
        c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
        i++;
      } else {
        c = 0xfffd;
      }
    } else if (c >= 0xd800 && c < 0xe000) {
      c = 0xfffd;
    }

    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xc0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xe0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (c & 0x3f));
    } else {
      out += static_cast<char>(0xf0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (c & 0x3f));
    }
  }

  return out;
}

std::string guidText(const uint8_t *g) {
  static const char Digits[] = "0123456789abcdef";
  // The first three fields are little endian, the rest is in byte order.
  static const int Order[16] = {3, 2, 1, 0, 5, 4, 7, 6,
                                8, 9, 10, 11, 12, 13, 14, 15};
  std::string out;

  for (int i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10)
      out += '-';

    out += Digits[g[Order[i]] >> 4];
    out += Digits[g[Order[i]] & 15];
  }

  return out;
}

bool fits(uint64_t offset, uint64_t size, uint64_t diskSize) {
  return size != 0 && offset <= diskSize && size <= diskSize - offset;
}

// The Apple partition map. The entries are at block 1 and on, in blocks of
// the size that the driver descriptor in block 0 gives (512 if it has none).
bool readApm(const archive::Source &disk, const uint8_t *first,
             std::vector<Partition> &out, std::string &error) {
  uint32_t blockSize = 512;

  if (first[0] == 'E' && first[1] == 'R') {
    const uint32_t declared = be16(first + 2);

    if (declared >= 512 && declared <= 65536 &&
        (declared & (declared - 1)) == 0)
      blockSize = declared;
  }

  std::vector<uint8_t> entry(blockSize);
  uint32_t count = 0;

  for (uint32_t i = 0; i < MaxEntries; i++) {
    if (i != 0 && i >= count)
      break;

    if (!fits(static_cast<uint64_t>(i + 1) * blockSize, blockSize,
              disk.size()))
      break;

    if (!disk.read(static_cast<uint64_t>(i + 1) * blockSize, entry.data(),
                   entry.size(), error))
      return false;

    if (entry[0] != 'P' || entry[1] != 'M')
      break;

    if (i == 0)
      count = std::min<uint32_t>(be32(entry.data() + 4), MaxEntries);

    const uint64_t start = static_cast<uint64_t>(be32(entry.data() + 8)) *
                           blockSize;
    const uint64_t size = static_cast<uint64_t>(be32(entry.data() + 12)) *
                          blockSize;

    if (!fits(start, size, disk.size()))
      continue;

    Partition partition;
    partition.scheme = "apm";
    partition.name = cString(entry.data() + 16, 32);
    partition.type = cString(entry.data() + 48, 32);
    partition.offset = start;
    partition.size = size;
    out.push_back(partition);
  }

  return true;
}

bool readGpt(const archive::Source &disk, const uint8_t *header,
             std::vector<Partition> &out, std::string &error) {
  const uint64_t tableLba = le64(header + 72);
  const uint32_t count = le32(header + 80);
  const uint32_t entrySize = le32(header + 84);

  if (count == 0 || count > MaxEntries || entrySize < 128 ||
      entrySize > 4096 || tableLba > disk.size() / 512)
    return true;

  const uint64_t tableOffset = tableLba * 512;
  const uint64_t tableSize = static_cast<uint64_t>(count) * entrySize;

  if (!fits(tableOffset, tableSize, disk.size()))
    return true;

  std::vector<uint8_t> table(static_cast<size_t>(tableSize));

  if (!disk.read(tableOffset, table.data(), table.size(), error))
    return false;

  for (uint32_t i = 0; i < count; i++) {
    const uint8_t *entry = table.data() + static_cast<size_t>(i) * entrySize;
    bool used = false;

    for (int b = 0; b < 16; b++)
      used = used || entry[b] != 0;

    if (!used)
      continue;

    const uint64_t firstLba = le64(entry + 32);
    const uint64_t lastLba = le64(entry + 40);

    if (lastLba < firstLba || firstLba > disk.size() / 512)
      continue;

    const uint64_t size = (lastLba - firstLba + 1) * 512;

    if (!fits(firstLba * 512, size, disk.size()))
      continue;

    Partition partition;
    partition.scheme = "gpt";
    partition.type = guidText(entry);
    partition.name = utf16Name(entry + 56, 36);
    partition.offset = firstLba * 512;
    partition.size = size;
    out.push_back(partition);
  }

  return true;
}

void readMbr(const uint8_t *sector, uint64_t diskSize,
             std::vector<Partition> &out) {
  static const char Digits[] = "0123456789abcdef";

  for (int i = 0; i < 4; i++) {
    const uint8_t *entry = sector + 446 + 16 * i;
    const uint8_t type = entry[4];

    if (type == 0)
      continue;

    const uint64_t start = static_cast<uint64_t>(le32(entry + 8)) * 512;
    const uint64_t size = static_cast<uint64_t>(le32(entry + 12)) * 512;

    if (!fits(start, size, diskSize))
      continue;

    Partition partition;
    partition.scheme = "mbr";
    partition.type = std::string("0x") + Digits[type >> 4] + Digits[type & 15];
    partition.offset = start;
    partition.size = size;
    out.push_back(partition);
  }
}

} // unnamed namespace

bool readPartitions(const archive::Source &disk,
                    std::vector<Partition> &partitions, std::string &error) {
  partitions.clear();
  const uint64_t diskSize = disk.size();
  std::vector<Partition> found;

  if (diskSize >= 1024) {
    uint8_t head[1024];

    if (!disk.read(0, head, sizeof(head), error))
      return false;

    const bool gpt = memcmp(head + 512, "EFI PART", 8) == 0;

    if (gpt) {
      if (!readGpt(disk, head + 512, found, error))
        return false;
    } else if (head[0] == 'E' && head[1] == 'R') {
      if (!readApm(disk, head, found, error))
        return false;
    } else if (head[512] == 'P' && head[513] == 'M') {
      if (!readApm(disk, head, found, error))
        return false;
    } else if (head[510] == 0x55 && head[511] == 0xaa) {
      readMbr(head, diskSize, found);
    }
  }

  if (found.empty()) {
    Partition whole;
    whole.scheme = "none";
    whole.offset = 0;
    whole.size = diskSize;
    found.push_back(whole);
  }

  partitions.swap(found);
  return true;
}

} // namespace image
