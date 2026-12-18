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

#include "common/formats/image/udif.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <bzlib.h>

#include "common/plist/plist.h"
#include "common/formats/compress/adc.h"
#include "common/formats/compress/zlib.h"

namespace image {

namespace {

const size_t TrailerSize = 512;
// The largest XML property list that is read (the one of a 5 GB image has
// 0.5 MB).
const uint64_t MaxPlistSize = 64u << 20;
// The largest decompressed block. Images that hdiutil makes have blocks of up
// to 1 MiB; raw, zero and ignore blocks can be larger as they are not
// decompressed.
const uint64_t MaxDecodedBlock = 64u << 20;
const size_t TableHeaderSize = 204;
const size_t BlockEntrySize = 40;

uint32_t be32(const uint8_t *p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

uint64_t be64(const uint8_t *p) {
  return (static_cast<uint64_t>(be32(p)) << 32) | be32(p + 4);
}

bool addOverflows(uint64_t a, uint64_t b) { return a > UINT64_MAX - b; }

bool compressedType(uint32_t type) {
  return type == UDIF_ADC || type == UDIF_ZLIB || type == UDIF_BZIP2;
}

// Decodes the bzip2 streams of a block (one, or several one after the other)
// with libbz2. Bytes after the last stream that do not start another one are
// ignored, as the bzip2 tool does.
bool decodeBzip2(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error) {
  size_t inPos = 0;
  size_t outPos = 0;
  outSize = 0;

  for (;;) {
    bz_stream stream;
    memset(&stream, 0, sizeof(stream));

    if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK) {
      error = "out of memory";
      return false;
    }

    stream.next_in =
        reinterpret_cast<char *>(const_cast<uint8_t *>(in)) + inPos;
    stream.avail_in = static_cast<unsigned>(inSize - inPos);
    stream.next_out = reinterpret_cast<char *>(out) + outPos;
    stream.avail_out = static_cast<unsigned>(outCapacity - outPos);
    int result;

    do {
      result = BZ2_bzDecompress(&stream);
    } while (result == BZ_OK && stream.avail_in != 0 && stream.avail_out != 0);

    inPos = inSize - stream.avail_in;
    outPos = outCapacity - stream.avail_out;
    BZ2_bzDecompressEnd(&stream);
    outSize = outPos;

    if (result == BZ_OK) {
      error = inPos == inSize ? "truncated bzip2 data" : "output too large";
      return false;
    }

    if (result != BZ_STREAM_END) {
      error = result == BZ_DATA_ERROR_MAGIC ? "not a bzip2 stream"
              : result == BZ_MEM_ERROR      ? "out of memory"
                                            : "corrupt bzip2 data";
      return false;
    }

    if (inSize - inPos < 4 || memcmp(in + inPos, "BZh", 3) != 0 ||
        in[inPos + 3] < '1' || in[inPos + 3] > '9')
      return true;
  }
}

} // unnamed namespace

UdifImage::UdifImage(uint64_t cacheBytes)
    : file(nullptr), diskSize(0), cacheLimit(cacheBytes), cached(0) {}

UdifImage::~UdifImage() {}

bool UdifImage::open(const archive::Source &source, std::string &error) {
  file = nullptr;
  tableList.clear();
  blockList.clear();
  diskSize = 0;
  const uint64_t fileSize = source.size();

  if (fileSize < TrailerSize) {
    error = "not a UDIF disk image";
    return false;
  }

  uint8_t koly[TrailerSize];

  if (!source.read(fileSize - TrailerSize, koly, TrailerSize, error))
    return false;

  if (memcmp(koly, "koly", 4) != 0) {
    error = "not a UDIF disk image (no koly trailer)";
    return false;
  }

  const uint64_t dataOffset = be64(koly + 24);
  const uint64_t dataLength = be64(koly + 32);
  const uint64_t xmlOffset = be64(koly + 216);
  const uint64_t xmlLength = be64(koly + 224);

  if (xmlLength == 0) {
    error = "UDIF image without an XML property list is not supported";
    return false;
  }

  if (xmlLength > MaxPlistSize || addOverflows(xmlOffset, xmlLength) ||
      xmlOffset + xmlLength > fileSize - TrailerSize ||
      addOverflows(dataOffset, dataLength) ||
      dataOffset + dataLength > fileSize - TrailerSize) {
    error = "invalid UDIF trailer";
    return false;
  }

  std::string xml(static_cast<size_t>(xmlLength), '\0');

  if (!source.read(xmlOffset, reinterpret_cast<uint8_t *>(&xml[0]),
                   xml.size(), error))
    return false;

  plist::Value root;

  if (!plist::parse(xml, root) || !root.isDict()) {
    error = "invalid UDIF property list";
    return false;
  }

  const plist::Value &list = root["resource-fork"]["blkx"];

  if (!list.isArray() || list.size() == 0) {
    error = "UDIF property list without block tables";
    return false;
  }

  for (size_t t = 0; t < list.size(); t++) {
    const plist::Value &item = list[static_cast<int>(t)];
    const plist::Value &data = item["Data"];

    if (!item.isDict() || data.type != plist::Value::DATA ||
        data.string.size() < TableHeaderSize) {
      error = "invalid UDIF block table";
      return false;
    }

    const uint8_t *table =
        reinterpret_cast<const uint8_t *>(data.string.data());

    if (memcmp(table, "mish", 4) != 0 || be32(table + 4) != 1) {
      error = "invalid UDIF block table";
      return false;
    }

    UdifTable info;
    info.name = item["Name"].isString() ? item["Name"].string : "";
    info.id = static_cast<int32_t>(
        strtol(item["ID"].string.c_str(), nullptr, 10));
    info.sector = be64(table + 8);
    info.sectors = be64(table + 16);
    const uint64_t base = be64(table + 24);
    const uint32_t count = be32(table + 200);

    if (count > (data.string.size() - TableHeaderSize) / BlockEntrySize) {
      error = "UDIF block table is truncated";
      return false;
    }

    for (uint32_t i = 0; i < count; i++) {
      const uint8_t *entry = table + TableHeaderSize + i * BlockEntrySize;
      UdifBlock block;
      block.type = be32(entry);
      block.sector = be64(entry + 8);
      block.sectors = be64(entry + 16);
      block.offset = be64(entry + 24);
      block.length = be64(entry + 32);

      if (block.type == UDIF_COMMENT || block.type == UDIF_END)
        continue;

      if (block.type == UDIF_LZFSE || block.type == UDIF_LZMA ||
          (block.type != UDIF_ZERO && block.type != UDIF_RAW &&
           block.type != UDIF_IGNORE && !compressedType(block.type))) {
        error = "unsupported UDIF block type";
        return false;
      }

      // The sectors are counted from the start of the table.
      if (addOverflows(block.sector, info.sector) ||
          block.sectors > (UINT64_MAX >> 10) ||
          block.sector + info.sector > (UINT64_MAX >> 10) - block.sectors) {
        error = "invalid UDIF block";
        return false;
      }

      block.sector += info.sector;

      if (block.sectors == 0)
        continue;

      if (block.type == UDIF_ZERO || block.type == UDIF_IGNORE) {
        block.offset = 0;
        block.length = 0;
      } else {
        if (addOverflows(block.offset, base) ||
            addOverflows(block.offset + base, dataOffset) ||
            addOverflows(block.offset + base + dataOffset, block.length) ||
            block.offset + base + dataOffset + block.length >
                dataOffset + dataLength) {
          error = "UDIF block outside the data fork";
          return false;
        }

        block.offset += base + dataOffset;

        if (block.type == UDIF_RAW &&
            block.length < block.sectors * SectorSize) {
          error = "invalid UDIF block";
          return false;
        }

        if (compressedType(block.type) &&
            (block.sectors * SectorSize > MaxDecodedBlock ||
             block.length > MaxDecodedBlock + (1u << 20))) {
          error = "UDIF block too large";
          return false;
        }
      }

      blockList.push_back(block);
    }

    tableList.push_back(info);
  }

  std::stable_sort(blockList.begin(), blockList.end(),
                   [](const UdifBlock &a, const UdifBlock &b) {
                     return a.sector < b.sector;
                   });

  for (size_t i = 0; i < blockList.size(); i++) {
    if (i > 0 &&
        blockList[i - 1].sector + blockList[i - 1].sectors >
            blockList[i].sector) {
      error = "overlapping UDIF blocks";
      return false;
    }

    diskSize =
        std::max(diskSize, (blockList[i].sector + blockList[i].sectors) *
                               SectorSize);
  }

  file = &source;
  return true;
}

bool UdifImage::decode(size_t index, Decoded &out, std::string &error) const {
  const UdifBlock &block = blockList[index];
  const size_t size = static_cast<size_t>(block.sectors * SectorSize);
  std::vector<uint8_t> stored(static_cast<size_t>(block.length));

  if (!file->read(block.offset, stored.data(), stored.size(), error))
    return false;

  // One byte more than the block, so that data that is too long is seen.
  out.reset(new std::vector<uint8_t>(size + 1));
  size_t produced = 0;
  bool ok;

  if (block.type == UDIF_ZLIB) {
    ok = compress::decodeZlib(stored.data(), stored.size(), out->data(),
                              size + 1, produced, error) == compress::ZLIB_OK;
  } else if (block.type == UDIF_BZIP2) {
    ok = decodeBzip2(stored.data(), stored.size(), out->data(), size + 1,
                     produced, error);
  } else {
    ok = compress::decodeAdc(stored.data(), stored.size(), out->data(),
                             size + 1, produced, error);
  }

  if (!ok)
    return false;

  if (produced != size) {
    error = "UDIF block has the wrong size";
    return false;
  }

  out->resize(size);

  return true;
}

bool UdifImage::readBlock(size_t index, uint64_t offsetInBlock,
                          uint8_t *buffer, size_t size,
                          std::string &error) const {
  const UdifBlock &block = blockList[index];

  switch (block.type) {
  case UDIF_ZERO:
  case UDIF_IGNORE:
    memset(buffer, 0, size);
    return true;
  case UDIF_RAW:
    return file->read(block.offset + offsetInBlock, buffer, size, error);
  default:
    break;
  }

  Decoded data;
  {
    platform::MutexLock lock(mutex);
    std::map<size_t, Entry>::iterator it = cache.find(index);

    if (it != cache.end()) {
      order.splice(order.begin(), order, it->second.position);
      data = it->second.data;
    }
  }

  if (!data) {
    if (!decode(index, data, error))
      return false;

    platform::MutexLock lock(mutex);

    if (!cache.count(index)) {
      order.push_front(index);
      Entry entry;
      entry.data = data;
      entry.position = order.begin();
      cache[index] = entry;
      cached += data->size();

      // Drop the oldest blocks, but keep the one that was just added.
      while (cached > cacheLimit && order.size() > 1) {
        const size_t oldest = order.back();
        order.pop_back();
        cached -= cache[oldest].data->size();
        cache.erase(oldest);
      }
    }
  }

  memcpy(buffer, data->data() + offsetInBlock, size);
  return true;
}

bool UdifImage::read(uint64_t offset, uint8_t *buffer, size_t size,
                     std::string &error) const {
  if (!file) {
    error = "the disk image is not open";
    return false;
  }

  if (offset > diskSize || size > diskSize - offset) {
    error = "read outside of the disk image";
    return false;
  }

  while (size > 0) {
    // The last block that starts at or before the offset.
    const uint64_t sector = offset / SectorSize;
    size_t lo = 0;
    size_t hi = blockList.size();

    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;

      if (blockList[mid].sector <= sector)
        lo = mid + 1;
      else
        hi = mid;
    }

    uint64_t gapEnd;
    size_t index = 0;
    bool inBlock = false;

    if (lo > 0) {
      index = lo - 1;
      const UdifBlock &block = blockList[index];
      inBlock = sector < block.sector + block.sectors;
    }

    if (inBlock) {
      const UdifBlock &block = blockList[index];
      const uint64_t start = block.sector * SectorSize;
      const uint64_t end = start + block.sectors * SectorSize;
      const size_t part =
          static_cast<size_t>(std::min<uint64_t>(size, end - offset));

      if (!readBlock(index, offset - start, buffer, part, error))
        return false;

      offset += part;
      buffer += part;
      size -= part;
      continue;
    }

    // A gap: zeros up to the next block.
    gapEnd = lo < blockList.size() ? blockList[lo].sector * SectorSize
                                   : offset + size;
    const size_t part =
        static_cast<size_t>(std::min<uint64_t>(size, gapEnd - offset));
    memset(buffer, 0, part);
    offset += part;
    buffer += part;
    size -= part;
  }

  return true;
}

} // namespace image
