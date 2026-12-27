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

#include "common/formats/archive/bom.h"

#include <algorithm>
#include <map>
#include <utility>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom-store.h"

namespace archive {
namespace {

const BomStoreLayout StoreLayout = {/*alignment=*/1, /*minimumSlots=*/1,
                                    /*slotMultiple=*/1};
const BomTreeLayout PathTree = {4096, BOM_KEYS_IN_BLOCKS, 0};
const BomTreeLayout LinkTree = {64, BOM_KEYS_IN_BLOCKS, 0};
const BomTreeLayout VIndexTree = {128, BOM_KEYS_IN_BLOCKS, 0};
// Blocks of one entry: record, path key, path value, and for hard links more.
const size_t MaxEntries = size_t(1) << 28;

const uint16_t RecordSummed = 0xf;
const uint16_t RecordUnsummed = 0x1;
const uint16_t RecordThin = 0x1000;
const uint16_t RecordUniversal = 0x2000;

util::Bytes number(uint32_t value) {
  util::Bytes bytes;
  util::appendBE32(bytes, value);
  return bytes;
}

util::Bytes record(const BomEntry &entry) {
  uint16_t flags = entry.summed ? RecordSummed : RecordUnsummed;
  if (!entry.archs.empty())
    flags |= entry.universal ? RecordUniversal : RecordThin;

  util::Bytes bytes;
  bytes.push_back(static_cast<uint8_t>(entry.type));
  bytes.push_back(1);
  util::appendBE16(bytes, flags);
  util::appendBE16(bytes, static_cast<uint16_t>(entry.mode));
  util::appendBE32(bytes, entry.uid);
  util::appendBE32(bytes, entry.gid);
  util::appendBE32(bytes, entry.mtime);
  util::appendBE32(bytes, static_cast<uint32_t>(entry.size));
  bytes.push_back(1);
  if (entry.type != BOM_DIRECTORY && entry.summed)
    util::appendBE32(bytes, entry.checksum);
  if (entry.type == BOM_SYMLINK) {
    util::appendBE32(bytes, static_cast<uint32_t>(entry.target.size() + 1));
    util::append(bytes, entry.target);
    bytes.push_back(0);
  }
  if (!entry.archs.empty()) {
    bytes.push_back(1);
    util::appendBE32(bytes, static_cast<uint32_t>(entry.archs.size()));
    for (const BomArch &arch : entry.archs) {
      util::appendBE32(bytes, arch.cputype);
      util::appendBE32(bytes, arch.cpusubtype);
      util::appendBE32(bytes, arch.size);
      util::appendBE32(bytes, arch.checksum);
    }
  }
  bytes.resize(bytes.size() + 8);
  return bytes;
}

bool isValidName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find('/') == std::string::npos &&
         name.find('\0') == std::string::npos;
}

bool check(const std::vector<BomEntry> &entries, std::string &error) {
  if (entries.empty() || entries.size() > MaxEntries) {
    error = entries.empty() ? "a Bom needs the entry \".\""
                            : "too many entries for a Bom";
    return false;
  }
  for (size_t i = 0; i < entries.size(); ++i) {
    const BomEntry &entry = entries[i];
    bool valid;
    if (i == 0)
      valid = entry.parent == NoBomEntry && entry.name == "." &&
              entry.type == BOM_DIRECTORY;
    else
      valid = entry.parent < i && entries[entry.parent].type == BOM_DIRECTORY &&
              isValidName(entry.name);
    if (entry.linkOf != NoBomEntry)
      valid = valid && entry.linkOf < i && entry.type != BOM_DIRECTORY &&
              entries[entry.linkOf].type == entry.type &&
              entries[entry.linkOf].linkOf == NoBomEntry;
    if (!valid) {
      error = "invalid entry of a Bom: " + entry.name;
      return false;
    }
  }
  return true;
}

} // unnamed namespace

uint64_t bomDirectorySize(size_t entries) {
  return 32 * (static_cast<uint64_t>(entries) + 2);
}

std::vector<BomTotal> sumBomTotals(const std::vector<BomEntry> &entries) {
  std::vector<BomTotal> totals(1, BomTotal());
  std::map<uint32_t, size_t> positions;
  bool found = false;
  for (const BomEntry &entry : entries) {
    if (entry.type == BOM_DIRECTORY)
      continue;
    found = true;
    if (entry.linkOf != NoBomEntry)
      continue;
    // The sums are cut to 32 bits.
    if (entry.archs.empty())
      totals[0].size += static_cast<uint32_t>(entry.size);
    for (const BomArch &arch : entry.archs) {
      auto position = positions.insert(std::make_pair(arch.cputype,
                                                      totals.size()));
      if (position.second) {
        BomTotal total = {arch.cputype, 0};
        totals.push_back(total);
      }
      totals[position.first->second].size += arch.size;
    }
  }
  if (!found)
    totals.clear();
  return totals;
}

bool writeBom(const std::vector<BomEntry> &entries,
              const std::vector<BomTotal> &totals, std::vector<uint8_t> &bom,
              std::string &error) {
  if (!check(entries, error))
    return false;

  // Paths are numbered from 1 in the order of their keys: the number of the
  // directory, then the name. That is breadth first with sorted names.
  std::vector<std::vector<size_t>> children(entries.size());
  for (size_t i = 1; i < entries.size(); ++i)
    children[entries[i].parent].push_back(i);

  std::vector<size_t> order(1, 0);
  order.reserve(entries.size());
  for (size_t i = 0; i < order.size(); ++i) {
    std::vector<size_t> &below = children[order[i]];
    std::sort(below.begin(), below.end(), [&](size_t a, size_t b) {
      return entries[a].name < entries[b].name;
    });
    for (size_t j = 1; j < below.size(); ++j)
      if (entries[below[j - 1]].name == entries[below[j]].name) {
        error = "a Bom cannot have two entries of the name " +
                entries[below[j]].name;
        return false;
      }
    order.insert(order.end(), below.begin(), below.end());
  }

  std::vector<uint32_t> ids(entries.size());
  for (size_t i = 0; i < order.size(); ++i)
    ids[order[i]] = static_cast<uint32_t>(i + 1);

  BomStoreWriter blocks(StoreLayout);
  const uint32_t info = blocks.reserve();
  util::Bytes infoBytes = number(1);
  util::appendBE32(infoBytes, static_cast<uint32_t>(entries.size() + 1));
  util::appendBE32(infoBytes, static_cast<uint32_t>(totals.size()));
  for (const BomTotal &total : totals) {
    util::appendBE32(infoBytes, total.cputype);
    util::appendBE32(infoBytes, 0);
    util::appendBE32(infoBytes, total.size);
    util::appendBE32(infoBytes, 0);
  }
  blocks.set(info, infoBytes);

  // Hard links share the record of the first name.
  std::vector<uint32_t> records(entries.size());
  std::vector<BomTreePair> paths;
  std::vector<BomTreePair> largeSizes;
  std::map<size_t, std::vector<size_t>> links;
  for (size_t i = 0; i < entries.size(); ++i) {
    const BomEntry &entry = entries[i];
    if (entry.linkOf != NoBomEntry) {
      records[i] = records[entry.linkOf];
      std::vector<size_t> &names = links[entry.linkOf];
      if (names.empty())
        names.push_back(entry.linkOf);
      names.push_back(i);
      continue;
    }
    records[i] = blocks.add(record(entry));
    if (entry.size > UINT32_MAX) {
      util::Bytes size;
      util::appendBE64(size, entry.size);
      BomTreePair pair = {0, blocks.add(number(records[i]))};
      pair.value = blocks.add(size);
      largeSizes.push_back(pair);
    }
  }

  for (size_t index : order) {
    const BomEntry &entry = entries[index];
    util::Bytes value = number(ids[index]);
    util::appendBE32(value, records[index]);
    util::Bytes key = number(index ? ids[entry.parent] : 0);
    util::append(key, entry.name);
    key.push_back(0);
    BomTreePair pair = {blocks.add(value), 0};
    pair.key = blocks.add(key);
    paths.push_back(pair);
  }

  // The trees of hard links have the paths as keys, with empty values.
  std::vector<std::string> pathNames(entries.size());
  pathNames[0] = ".";
  for (size_t i = 1; i < entries.size(); ++i)
    pathNames[i] = pathNames[entries[i].parent] + '/' + entries[i].name;

  std::vector<BomTreePair> linkHeads;
  for (const auto &link : links) {
    std::vector<std::string> names;
    for (size_t index : link.second)
      names.push_back(pathNames[index]);
    std::sort(names.begin(), names.end());

    std::vector<BomTreePair> pairs;
    for (const std::string &name : names) {
      util::Bytes key = util::toBytes(name);
      key.push_back(0);
      BomTreePair pair = {0, blocks.add(key)};
      pair.value = blocks.reserve();
      pairs.push_back(pair);
    }
    // 'links' is in the order of the first names, and so are their records.
    BomTreePair pair = {0, blocks.add(number(records[link.first]))};
    uint32_t tree;
    if (!blocks.addTree(LinkTree, pairs, tree, error))
      return false;
    pair.value = blocks.add(number(tree));
    linkHeads.push_back(pair);
  }

  uint32_t pathTree, linkTree, viewTree, sizeTree;
  if (!blocks.addTree(PathTree, paths, pathTree, error) ||
      !blocks.addTree(PathTree, linkHeads, linkTree, error))
    return false;
  // Always an empty tree, followed by five bytes that are zero.
  if (!blocks.addTree(VIndexTree, std::vector<BomTreePair>(), viewTree, error))
    return false;
  util::Bytes viewIndex = number(1);
  util::appendBE32(viewIndex, viewTree);
  viewIndex.resize(13);
  const uint32_t viewBlock = blocks.add(viewIndex);
  if (!blocks.addTree(PathTree, largeSizes, sizeTree, error))
    return false;

  const std::pair<const char *, uint32_t> variables[] = {
      {"BomInfo", info},
      {"Paths", pathTree},
      {"HLIndex", linkTree},
      {"VIndex", viewBlock},
      {"Size64", sizeTree}};
  for (const auto &variable : variables)
    if (!blocks.addVariable(variable.first, variable.second, error))
      return false;

  compress::MemorySink output;
  if (!blocks.write(output, error))
    return false;
  bom.swap(output.bytes);
  return true;
}

} // namespace archive
