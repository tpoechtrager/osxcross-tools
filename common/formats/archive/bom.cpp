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
#include <cstring>
#include <map>
#include <utility>

#include "common/base/util/bytes.h"

namespace archive {
namespace {

const size_t HeaderSize = 512;
const uint32_t PathNodeSize = 4096;
const uint32_t LinkNodeSize = 64;
const uint32_t VIndexNodeSize = 128;
// Blocks of one entry: record, path key, path value, and for hard links more.
const size_t MaxEntries = size_t(1) << 28;

const uint16_t RecordSummed = 0xf;
const uint16_t RecordUnsummed = 0x1;
const uint16_t RecordThin = 0x1000;
const uint16_t RecordUniversal = 0x2000;

// The blocks behind the header, and the table that finds them by number.
class Blocks {
public:
  Blocks() : body(HeaderSize), table(1) {}

  uint32_t reserve() {
    table.push_back(Range());
    return static_cast<uint32_t>(table.size() - 1);
  }

  // An empty block has the offset 0 in the table.
  void set(uint32_t number, const util::Bytes &data) {
    if (data.empty())
      return;
    table[number] = Range(body.size(), data.size());
    util::append(body, data);
  }

  uint32_t add(const util::Bytes &data) {
    uint32_t number = reserve();
    set(number, data);
    return number;
  }

  // Appends the variables and the block table and fills in the header.
  bool finish(const util::Bytes &variables, util::Bytes &file) {
    const size_t variablesOffset = body.size();
    util::append(body, variables);
    const size_t tableOffset = body.size();
    util::appendBE32(body, static_cast<uint32_t>(table.size()));
    for (const Range &range : table) {
      util::appendBE32(body, static_cast<uint32_t>(range.first));
      util::appendBE32(body, static_cast<uint32_t>(range.second));
    }
    // An empty free list: its count and the two pairs that always follow.
    body.resize(body.size() + 4 + 2 * 8);
    if (body.size() > UINT32_MAX)
      return false;

    std::memcpy(body.data(), "BOMStore", 8);
    const size_t fields[] = {1,
                             table.size() - 1,
                             tableOffset,
                             body.size() - tableOffset,
                             variablesOffset,
                             variables.size()};
    for (size_t i = 0; i < 6; ++i)
      util::writeBE32(body.data() + 8 + 4 * i,
                      static_cast<uint32_t>(fields[i]));
    file.swap(body);
    return true;
  }

private:
  typedef std::pair<size_t, size_t> Range; // offset and length

  util::Bytes body;
  std::vector<Range> table;
};

struct Pair {
  uint32_t value;
  uint32_t key;
};

util::Bytes node(bool leaf, size_t keys, uint32_t next, uint32_t previous,
                 uint32_t nodeSize, const std::vector<Pair> &pairs,
                 size_t first) {
  util::Bytes bytes;
  util::appendBE16(bytes, leaf ? 1 : 0);
  util::appendBE16(bytes, static_cast<uint16_t>(keys));
  util::appendBE32(bytes, next);
  util::appendBE32(bytes, previous);
  for (size_t i = first; i < first + keys; ++i) {
    util::appendBE32(bytes, pairs[i].value);
    util::appendBE32(bytes, pairs[i].key);
  }
  // A node that is no leaf has one more child, without a key.
  if (!leaf)
    util::appendBE32(bytes, pairs[first + keys].value);
  bytes.resize(nodeSize);
  return bytes;
}

// Adds a tree of the sorted 'pairs' and returns the block of its head. The
// nodes are filled completely.
uint32_t addTree(Blocks &blocks, std::vector<Pair> pairs, uint32_t nodeSize) {
  const size_t capacity = (nodeSize - 12) / 8;
  const uint32_t head = blocks.reserve();
  const uint32_t count = static_cast<uint32_t>(pairs.size());

  const size_t leaves =
      std::max<size_t>(1, (pairs.size() + capacity - 1) / capacity);
  std::vector<uint32_t> numbers(leaves);
  for (uint32_t &number : numbers)
    number = blocks.reserve();

  // For each node of a level: the node and the last key below it.
  std::vector<Pair> level;
  for (size_t i = 0; i < leaves; ++i) {
    const size_t first = i * capacity;
    const size_t keys = std::min(capacity, pairs.size() - first);
    blocks.set(numbers[i],
               node(true, keys, i + 1 < leaves ? numbers[i + 1] : 0,
                    i ? numbers[i - 1] : 0, nodeSize, pairs, first));
    Pair last = {numbers[i], keys ? pairs[first + keys - 1].key : 0};
    level.push_back(last);
  }

  while (level.size() > 1) {
    std::vector<Pair> above;
    for (size_t first = 0; first < level.size();) {
      size_t children = std::min(capacity, level.size() - first);
      // Leave two children for the last node.
      if (level.size() - first - children == 1)
        --children;
      Pair parent = {blocks.add(node(false, children - 1, 0, 0, nodeSize, level,
                                     first)),
                     level[first + children - 1].key};
      above.push_back(parent);
      first += children;
    }
    level.swap(above);
  }

  util::Bytes bytes = util::toBytes("tree");
  util::appendBE32(bytes, 1);
  util::appendBE32(bytes, level[0].value);
  util::appendBE32(bytes, nodeSize);
  util::appendBE32(bytes, count);
  bytes.push_back(0);
  blocks.set(head, bytes);
  return head;
}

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

  Blocks blocks;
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
  std::vector<Pair> paths;
  std::vector<Pair> largeSizes;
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
      Pair pair = {0, blocks.add(number(records[i]))};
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
    Pair pair = {blocks.add(value), 0};
    pair.key = blocks.add(key);
    paths.push_back(pair);
  }

  // The trees of hard links have the paths as keys, with empty values.
  std::vector<std::string> pathNames(entries.size());
  pathNames[0] = ".";
  for (size_t i = 1; i < entries.size(); ++i)
    pathNames[i] = pathNames[entries[i].parent] + '/' + entries[i].name;

  std::vector<Pair> linkHeads;
  for (const auto &link : links) {
    std::vector<std::string> names;
    for (size_t index : link.second)
      names.push_back(pathNames[index]);
    std::sort(names.begin(), names.end());

    std::vector<Pair> pairs;
    for (const std::string &name : names) {
      util::Bytes key = util::toBytes(name);
      key.push_back(0);
      Pair pair = {0, blocks.add(key)};
      pair.value = blocks.reserve();
      pairs.push_back(pair);
    }
    // 'links' is in the order of the first names, and so are their records.
    Pair pair = {0, blocks.add(number(records[link.first]))};
    pair.value = blocks.add(number(addTree(blocks, pairs, LinkNodeSize)));
    linkHeads.push_back(pair);
  }

  const uint32_t pathTree = addTree(blocks, paths, PathNodeSize);
  const uint32_t linkTree = addTree(blocks, linkHeads, PathNodeSize);
  // Always an empty tree, followed by five bytes that are zero.
  util::Bytes viewIndex = number(1);
  util::appendBE32(viewIndex,
                   addTree(blocks, std::vector<Pair>(), VIndexNodeSize));
  viewIndex.resize(13);
  const uint32_t viewBlock = blocks.add(viewIndex);
  const uint32_t sizeTree = addTree(blocks, largeSizes, PathNodeSize);

  const std::pair<const char *, uint32_t> names[] = {{"BomInfo", info},
                                                     {"Paths", pathTree},
                                                     {"HLIndex", linkTree},
                                                     {"VIndex", viewBlock},
                                                     {"Size64", sizeTree}};
  util::Bytes variables = number(5);
  for (const auto &variable : names) {
    util::appendBE32(variables, variable.second);
    variables.push_back(static_cast<uint8_t>(std::strlen(variable.first)));
    util::append(variables, std::string(variable.first));
  }

  if (!blocks.finish(variables, bom)) {
    error = "the Bom would be larger than 4 GiB";
    return false;
  }
  return true;
}

} // namespace archive
