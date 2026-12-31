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

#include "common/base/plist/plist.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/bytes.h"
#include "common/formats/compress/adc.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"

namespace image {

namespace {

// The largest XML property list that is read (the one of a 5 GB image has
// 0.5 MB).
const uint64_t MaxPlistSize = 64u << 20;
// The largest decompressed block. Images that hdiutil makes have blocks of up
// to 1 MiB; raw, zero and ignore blocks can be larger as they are not
// decompressed.
const uint64_t MaxDecodedBlock = 64u << 20;
const size_t TableHeaderSize = 204;
const size_t TableChecksumField = 64;
const size_t BlockEntrySize = 40;

bool addOverflows(uint64_t a, uint64_t b) { return a > UINT64_MAX - b; }

bool compressedType(uint32_t type) {
  return type == UDIF_ADC || type == UDIF_ZLIB || type == UDIF_BZIP2 ||
         type == UDIF_LZMA || type == UDIF_LZFSE;
}

} // unnamed namespace

UdifImage::UdifImage(uint64_t cacheBytes)
    : file(nullptr), readFailed(false), retainEntries(false), diskSize(0),
      cacheLimit(cacheBytes), masterChecksum(), dataChecksum(),
      dataForkOffset(0), dataForkLength(0), cached(0) {}

UdifImage::~UdifImage() {}

bool UdifImage::open(const archive::Source &source, std::string &error,
                     bool *unsupported) {
  if (unsupported)
    *unsupported = false;

  file = nullptr;
  tableList.clear();
  blockList.clear();
  others.clear();
  uuidBytes.clear();
  cache.clear();
  order.clear();
  cached = 0;
  readFailed = false;
  diskSize = 0;
  const uint64_t fileSize = source.size();

  if (fileSize < udif::TrailerSize) {
    error = "not a UDIF disk image";
    return false;
  }

  uint8_t koly[udif::TrailerSize];

  if (!source.read(fileSize - udif::TrailerSize, koly, udif::TrailerSize,
                   error))
    return false;

  if (!udif::hasMagic(koly)) {
    error = "not a UDIF disk image (no koly trailer)";
    return false;
  }

  if (udif::getVersion(koly) != 4 ||
      util::readBE32(koly + udif::HeaderSizeField) != udif::TrailerSize) {
    error = "unsupported UDIF trailer";
    return false;
  }

  const uint64_t dataOffset = udif::getDataForkOffset(koly);
  const uint64_t dataLength = udif::getDataForkLength(koly);
  const uint64_t xmlOffset = udif::getXmlOffset(koly);
  const uint64_t xmlLength = udif::getXmlLength(koly);

  if (xmlLength == 0) {
    error = "UDIF image without an XML property list is not supported";
    return false;
  }

  if (xmlLength > MaxPlistSize || addOverflows(xmlOffset, xmlLength) ||
      xmlOffset + xmlLength > fileSize - udif::TrailerSize ||
      addOverflows(dataOffset, dataLength) ||
      dataOffset + dataLength > fileSize - udif::TrailerSize) {
    error = "invalid UDIF trailer";
    return false;
  }

  std::string xml(static_cast<size_t>(xmlLength), '\0');

  if (!source.read(xmlOffset, reinterpret_cast<uint8_t *>(&xml[0]),
                   xml.size(), error))
    return false;

  plist::Value root;

  // Only XML: a binary property list can expand to far more than its size.
  if (xml.compare(0, 6, "bplist") == 0 || !plist::parse(xml, root) ||
      !root.isDict()) {
    error = "invalid UDIF property list";
    return false;
  }

  const plist::Value &list = root["resource-fork"]["blkx"];

  if (!list.isArray() || list.size() == 0) {
    error = "UDIF property list without block tables";
    return false;
  }

  for (const std::string &key : root["resource-fork"].keys) {
    if (key != "blkx" && key != "plst")
      others.push_back(key);
  }

  const plist::Value &uuid = root["resource-fork"]["uuid"][0]["Data"];

  if (uuid.type == plist::Value::DATA && uuid.string.size() == 16)
    uuidBytes = uuid.string;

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

    if (memcmp(table, "mish", 4) != 0 || util::readBE32(table + 4) != 1) {
      error = "invalid UDIF block table";
      return false;
    }

    UdifTable info;
    info.name = item["Name"].isString() ? item["Name"].string : "";
    info.id = static_cast<int32_t>(
        strtol(item["ID"].string.c_str(), nullptr, 10));
    info.sector = util::readBE64(table + 8);
    info.sectors = util::readBE64(table + 16);
    info.checksum = udif::getChecksum(table, TableChecksumField);
    const uint64_t base = util::readBE64(table + 24);
    const uint32_t count = util::readBE32(table + 200);

    if (count > (data.string.size() - TableHeaderSize) / BlockEntrySize) {
      error = "UDIF block table is truncated";
      return false;
    }

    for (uint32_t i = 0; i < count; i++) {
      const uint8_t *entry = table + TableHeaderSize + i * BlockEntrySize;
      UdifBlock block;
      block.table = static_cast<uint32_t>(tableList.size());
      block.type = util::readBE32(entry);
      block.sector = util::readBE64(entry + 8);
      block.sectors = util::readBE64(entry + 16);
      block.offset = util::readBE64(entry + 24);
      block.length = util::readBE64(entry + 32);
      block.comment = util::readBE32(entry + 4);

      if (retainEntries)
        info.entries.push_back(block);

      if (block.type == UDIF_COMMENT || block.type == UDIF_END)
        continue;

      if (block.type == UDIF_LZFSE && !compress::lzfseAvailable()) {
        if (unsupported)
          *unsupported = true;

        error = std::string("the image has LZFSE blocks (ULFO): ") +
                compress::lzfseUnavailableReason();
        return false;
      }

      if (block.type != UDIF_ZERO && block.type != UDIF_RAW &&
          block.type != UDIF_IGNORE && !compressedType(block.type)) {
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

    tableList.push_back(std::move(info));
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

  masterChecksum = udif::getChecksum(koly, udif::MasterChecksumField);
  dataChecksum = udif::getChecksum(koly, udif::DataChecksumField);
  dataForkOffset = dataOffset;
  dataForkLength = dataLength;
  file = &source;
  return true;
}

bool UdifImage::readFile(uint64_t offset, uint8_t *buffer, size_t size,
                         std::string &error) const {
  if (file->read(offset, buffer, size, error))
    return true;

  readFailed = true;
  return false;
}

bool UdifImage::decode(size_t index, Decoded &out, std::string &error) const {
  const UdifBlock &block = blockList[index];
  const size_t size = static_cast<size_t>(block.sectors * SectorSize);
  std::vector<uint8_t> stored(static_cast<size_t>(block.length));

  if (!readFile(block.offset, stored.data(), stored.size(), error))
    return false;

  // One byte more than the block, so that data that is too long is seen.
  out.reset(new std::vector<uint8_t>(size + 1));
  size_t produced = 0;
  bool ok;

  if (block.type == UDIF_ZLIB) {
    ok = compress::decodeZlib(stored.data(), stored.size(), out->data(),
                              size + 1, produced, error) == compress::ZLIB_OK;
  } else if (block.type == UDIF_LZFSE) {
    ok = compress::decodeLzfse(stored.data(), stored.size(), out->data(),
                               size + 1, produced, error);
  } else if (block.type == UDIF_LZMA) {
    ok = compress::decodeXz(stored.data(), stored.size(), out->data(),
                            size + 1, produced, error);
  } else if (block.type == UDIF_BZIP2) {
    ok = compress::decodeBzip2(stored.data(), stored.size(), out->data(),
                               size + 1, produced, error);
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
    return readFile(block.offset + offsetInBlock, buffer, size, error);
  default:
    break;
  }

  Decoded data;
  {
    platform::MutexLock lock(mutex);

    for (;;) {
      std::map<size_t, Entry>::iterator it = cache.find(index);

      if (it != cache.end()) {
        order.splice(order.begin(), order, it->second.position);
        data = it->second.data;
        break;
      }

      if (decoding.insert(index).second)
        break; // this thread decodes it

      decoded.wait(mutex);
    }
  }

  if (!data) {
    const bool ok = decode(index, data, error);
    platform::MutexLock lock(mutex);
    decoding.erase(index);
    decoded.notifyAll();

    // A thread that waited decodes it again and gets the error itself.
    if (!ok)
      return false;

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
