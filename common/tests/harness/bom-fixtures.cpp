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

#include "common/tests/harness/bom-fixtures.h"

#include <algorithm>

#include "common/formats/archive/bom-store.h"
#include "common/formats/compress/sink.h"
#include "test-framework/test.h"

namespace harness {

util::Bytes makeBomRecord(uint8_t type, uint32_t mode, uint32_t uid,
                          uint32_t gid, uint32_t mtime, uint32_t size,
                          const util::Bytes &extra) {
  util::Bytes record = {type, 1, 0, 0xf};
  util::appendBE16(record, static_cast<uint16_t>(mode));
  util::appendBE32(record, uid);
  util::appendBE32(record, gid);
  util::appendBE32(record, mtime);
  util::appendBE32(record, size);
  record.push_back(1);
  record.insert(record.end(), extra.begin(), extra.end());
  record.insert(record.end(), 8, 0);
  return record;
}

util::Bytes makeBomFile(const std::vector<BomFixturePath> &paths,
                        uint32_t largeRecordPath, uint64_t largeSize,
                        bool damagedLinkIndex) {
  const archive::BomStoreLayout layout = {1, 1, 1};
  const archive::BomTreeLayout tree = {4096, archive::BOM_KEYS_IN_BLOCKS, 0};
  archive::BomStoreWriter store(layout);
  std::string error;
  std::vector<std::pair<util::Bytes, archive::BomTreePair>> entries;
  uint32_t largeRecord = 0;
  store.reserve(); // block 1, which stays empty

  for (const BomFixturePath &path : paths) {
    util::Bytes key, value;
    util::appendBE32(key, path.parent);
    key.insert(key.end(), path.name.begin(), path.name.end());
    key.push_back(0);
    const uint32_t record = store.add(path.record);
    util::appendBE32(value, path.number);
    util::appendBE32(value, record);

    if (path.number == largeRecordPath)
      largeRecord = record;

    const archive::BomTreePair pair = {store.add(value), store.add(key)};
    entries.push_back(std::make_pair(key, pair));
  }

  std::sort(entries.begin(), entries.end(),
            [](const std::pair<util::Bytes, archive::BomTreePair> &a,
               const std::pair<util::Bytes, archive::BomTreePair> &b) {
              return a.first < b.first;
            });
  std::vector<archive::BomTreePair> pairs;

  for (const auto &entry : entries)
    pairs.push_back(entry.second);

  uint32_t head;
  REQUIRE(store.addTree(tree, pairs, head, error));
  REQUIRE(store.addVariable("Paths", head, error));

  if (largeRecord) {
    util::Bytes key, value;
    util::appendBE32(key, largeRecord);
    util::appendBE64(value, largeSize);
    const archive::BomTreePair pair = {store.add(value), store.add(key)};
    REQUIRE(store.addTree(tree, {pair}, head, error));
    REQUIRE(store.addVariable("Size64", head, error));
  }

  if (damagedLinkIndex)
    REQUIRE(store.addVariable("HLIndex", store.add(util::Bytes(3, 7)), error));

  compress::MemorySink sink;
  REQUIRE(store.write(sink, error));
  return sink.bytes;
}

} // namespace harness
