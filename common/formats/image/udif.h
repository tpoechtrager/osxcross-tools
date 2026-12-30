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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_H

// A reader for UDIF disk images (.dmg): a data fork of compressed blocks, an
// XML property list with the block tables ("blkx", one per partition) and a
// 512 byte trailer ("koly") that points to both. The image is presented as
// the disk that it contains: a Source of bytes at any offset. A read
// decompresses only the blocks that it needs and keeps the last ones in a
// cache of a fixed size, so that the memory does not depend on the size of
// the image.
//
// Block types: stored (raw), zero, ignore (zero as well), zlib, bzip2, ADC and
// LZMA (UDIF type 0x80000008, "ULMO": an xz stream) and LZFSE (type
// 0x80000007, "ULFO"). LZFSE needs the LZFSE library (compress/lzfse.h);
// without it an image with such blocks is refused when it is opened.

#include <atomic>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/formats/archive/source.h"

namespace image {

const uint32_t SectorSize = 512;

// The block types of the block tables.
enum UdifBlockType {
  UDIF_ZERO = 0,
  UDIF_RAW = 1,
  UDIF_IGNORE = 2,
  UDIF_ADC = 0x80000004u,
  UDIF_ZLIB = 0x80000005u,
  UDIF_BZIP2 = 0x80000006u,
  UDIF_LZFSE = 0x80000007u,
  UDIF_LZMA = 0x80000008u,
  UDIF_COMMENT = 0x7ffffffeu,
  UDIF_END = 0xffffffffu
};

// One block: 'sectors' sectors of the disk starting at 'sector', stored in
// 'length' bytes at 'offset' in the file.
struct UdifBlock {
  uint32_t type;
  uint64_t sector;
  uint64_t sectors;
  uint64_t offset;
  uint64_t length;
  uint32_t table; // the index in tables()
  uint32_t comment; // the second field of the entry
};

// One block table, which belongs to one partition of the disk (or to the
// driver descriptor and the maps in front of them).
struct UdifTable {
  std::string name;
  int32_t id;
  uint64_t sector;
  uint64_t sectors;
  // Of its blocks, see udif-checksum.h.
  udif::Checksum checksum;
  // All entries as stored, with those that end the table: 'sector' counts
  // from the start of the table and 'offset' from the data of the image.
  // Empty unless keepEntries() was called.
  std::vector<UdifBlock> entries;
};

class UdifImage : public archive::Source {
public:
  // 'cacheBytes' is the most memory that decompressed blocks may use (at
  // least one block is kept).
  explicit UdifImage(uint64_t cacheBytes = 32u << 20);
  ~UdifImage();

  UdifImage(const UdifImage &) = delete;
  UdifImage &operator=(const UdifImage &) = delete;

  // Makes open() fill UdifTable::entries.
  void keepEntries() { retainEntries = true; }

  // Reads the trailer and the block tables. 'file' must stay valid as long as
  // the image is used. Fails with a message if the file is not a UDIF image
  // or if its tables are inconsistent (blocks outside the file, overlapping
  // blocks, unsupported block types).
  // If supplied, 'unsupported' reports a missing compression library.
  bool open(const archive::Source &file, std::string &error,
            bool *unsupported = nullptr);

  // In the order of the property list.
  const std::vector<UdifTable> &tables() const { return tableList; }
  // In the order of their sectors.
  const std::vector<UdifBlock> &blocks() const { return blockList; }
  // What the property list has besides the block tables and "plst", such as
  // the licence of an image that asks to accept one: the names of the kinds.
  const std::vector<std::string> &otherResources() const { return others; }
  // The 16 bytes of the "uuid" resource, or empty.
  const std::string &uuid() const { return uuidBytes; }
  // The checksums of the trailer and the place of the data fork in the file.
  udif::Checksum getMasterChecksum() const { return masterChecksum; }
  udif::Checksum getDataChecksum() const { return dataChecksum; }
  uint64_t getDataForkOffset() const { return dataForkOffset; }
  uint64_t getDataForkLength() const { return dataForkLength; }

  // The size of the disk in bytes: the end of the last block.
  uint64_t size() const override { return diskSize; }

  // Reads bytes of the disk. Sectors that no block covers read as zeros. May
  // be called by several threads at once; a block that one of them decodes is
  // not decoded by the others, which wait for it.
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

  // Whether a read of the file failed. Otherwise a read() that fails means
  // that the image is damaged.
  bool hasReadError() const { return readFailed; }

private:
  bool readFile(uint64_t offset, uint8_t *buffer, size_t size,
                std::string &error) const;

  typedef std::shared_ptr<std::vector<uint8_t> > Decoded;

  bool decode(size_t index, Decoded &out, std::string &error) const;
  bool readBlock(size_t index, uint64_t offsetInBlock, uint8_t *buffer,
                 size_t size, std::string &error) const;

  const archive::Source *file;
  mutable std::atomic<bool> readFailed;
  std::vector<UdifTable> tableList;
  std::vector<UdifBlock> blockList; // sorted by sector
  std::vector<std::string> others;
  std::string uuidBytes;
  bool retainEntries;
  uint64_t diskSize;
  uint64_t cacheLimit;
  udif::Checksum masterChecksum;
  udif::Checksum dataChecksum;
  uint64_t dataForkOffset;
  uint64_t dataForkLength;

  // The decoded blocks that were used last, the newest at the front.
  mutable platform::Mutex mutex;
  mutable std::list<size_t> order;
  struct Entry {
    Decoded data;
    std::list<size_t>::iterator position;
  };
  mutable std::map<size_t, Entry> cache;
  mutable uint64_t cached;
  // The blocks that a thread decodes now; 'decoded' is signaled for each.
  mutable std::set<size_t> decoding;
  mutable platform::Condition decoded;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_H
