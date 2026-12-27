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

#include "common/formats/image/hfs-btree-writer.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"

namespace image {

namespace {

// The kinds of nodes.
const uint8_t LeafNode = 0xff; // -1
const uint8_t IndexNode = 0;
const uint8_t HeaderNode = 1;
const uint8_t MapNode = 2;

const size_t DescriptorSize = 14;
const size_t HeaderRecordSize = 106;
const size_t UserDataSize = 128;
// Of a node of the tree file, after which the file grows.
const uint64_t ClumpSize = 65536;
const uint64_t FreeNodes = 8;

size_t even(size_t size) { return size + (size & 1); }

// Writes the descriptor and the offsets of the records of a node, which are
// already in 'node' after the descriptor, and end at 'end'.
void finishNode(std::vector<uint8_t> &node, uint32_t forward,
                uint32_t backward, uint8_t kind, uint8_t height,
                const std::vector<size_t> &starts, size_t end) {
  util::writeBE32(&node[0], forward);
  util::writeBE32(&node[4], backward);
  node[8] = kind;
  node[9] = height;
  util::writeBE16(&node[10], static_cast<uint16_t>(starts.size()));

  for (size_t i = 0; i <= starts.size(); ++i) {
    const size_t offset = i < starts.size() ? starts[i] : end;
    util::writeBE16(&node[node.size() - 2 * (i + 1)],
                    static_cast<uint16_t>(offset));
  }
}

} // unnamed namespace

HfsBTreeWriter::HfsBTreeWriter(uint32_t nodeSize, uint32_t maxKeyLength,
                               uint32_t attributes, uint8_t keyCompare)
    : nodeSize(nodeSize), maxKeyLength(maxKeyLength), attributes(attributes),
      keyCompare(keyCompare), offsets(1, 0), depth(0), root(0), lastLeaf(0),
      mapNodes(0), totalNodes(0) {}

bool HfsBTreeWriter::add(const std::vector<uint8_t> &key,
                         const std::vector<uint8_t> &data,
                         std::string &error) {
  if (key.size() > maxKeyLength) {
    error = "a B-tree key is too long";
    return false;
  }

  const size_t size = even(2 + key.size()) + even(data.size());

  // A node holds the descriptor, the record and two offsets.
  if (DescriptorSize + size + 4 > nodeSize) {
    error = "a B-tree record does not fit into a node";
    return false;
  }

  if (getRecordCount() >= UINT32_MAX) {
    error = "too many records for a B-tree";
    return false;
  }

  util::appendBE16(records, static_cast<uint16_t>(key.size()));
  records.insert(records.end(), key.begin(), key.end());
  records.resize(records.size() + (key.size() & 1));
  records.insert(records.end(), data.begin(), data.end());
  records.resize(records.size() + (data.size() & 1));
  offsets.push_back(records.size());
  return true;
}

size_t HfsBTreeWriter::getKeyLength(size_t record) const {
  return util::readBE16(&records[offsets[record]]);
}

uint8_t *HfsBTreeWriter::getData(size_t record) {
  return &records[offsets[record] + even(2 + getKeyLength(record))];
}

size_t HfsBTreeWriter::getIndexRecordSize(size_t keyRecord) const {
  const size_t key = attributes & HfsTreeVariableIndexKeys
                         ? getKeyLength(keyRecord)
                         : maxKeyLength;
  return even(2 + key) + 4;
}

// Adds the nodes of one level above the 'count' items from 'below': records
// for the leaves (height 1), else the nodes of the level below.
bool HfsBTreeWriter::layoutLevel(size_t below, size_t count, uint8_t height,
                                 std::string &error) {
  const size_t start = nodes.size();
  size_t used = 0;

  for (size_t i = 0; i < count; ++i) {
    const size_t keyRecord = height == 1 ? i : nodes[below + i].keyRecord;
    const size_t size = height == 1 ? offsets[i + 1] - offsets[i]
                                    : getIndexRecordSize(keyRecord);

    // The offset of the record and the one of the free space.
    if (nodes.size() == start || used + size + 2 > nodeSize) {
      const Node node = {below + i, 0, keyRecord, 0, 0, height};
      nodes.push_back(node);
      used = DescriptorSize + 2;
    }

    ++nodes.back().count;
    used += size + 2;
  }

  if (nodes.size() >= UINT32_MAX / 2) {
    error = "too many nodes for a B-tree";
    return false;
  }

  for (size_t i = start; i < nodes.size(); ++i) {
    nodes[i].forward =
        i + 1 < nodes.size() ? static_cast<uint32_t>(i + 2) : 0;
    nodes[i].backward = i > start ? static_cast<uint32_t>(i) : 0;
  }

  return true;
}

bool HfsBTreeWriter::finish(std::string &error) {
  // An index level with one record in each node is as long as the level
  // below it, and the tree would never get a root.
  if (DescriptorSize + 2 + 2 * (even(2 + maxKeyLength) + 4 + 2) > nodeSize) {
    error = "the nodes of the B-tree are too small for two of its longest "
            "keys";
    return false;
  }

  nodes.clear();
  depth = 0;
  size_t below = 0;
  size_t count = getRecordCount();

  while (count > 0 && (depth == 0 || count > 1)) {
    const size_t start = nodes.size();

    if (!layoutLevel(below, count, static_cast<uint8_t>(depth + 1), error))
      return false;

    ++depth;

    if (depth == 1)
      lastLeaf = static_cast<uint32_t>(nodes.size());

    below = start;
    count = nodes.size() - start;
  }

  root = static_cast<uint32_t>(nodes.size());

  // Map nodes are needed if the map of the header node is too small.
  const uint64_t headerBits = (nodeSize - 256) * 8;
  const uint64_t mapBits = (nodeSize - 20) * 8;
  const uint64_t clumpNodes = ClumpSize / nodeSize;
  const uint64_t used = 1 + nodes.size();
  uint64_t maps = 0;
  uint64_t total;

  for (;;) {
    total = used + maps + FreeNodes;
    total = (total + clumpNodes - 1) / clumpNodes * clumpNodes;
    const uint64_t need =
        total <= headerBits ? 0
                            : (total - headerBits + mapBits - 1) / mapBits;

    if (need == maps)
      break;

    maps = need;
  }

  if (total >= UINT32_MAX) {
    error = "too many nodes for a B-tree";
    return false;
  }

  mapNodes = static_cast<uint32_t>(maps);
  totalNodes = static_cast<uint32_t>(total);
  return true;
}

uint64_t HfsBTreeWriter::size() const {
  return static_cast<uint64_t>(totalNodes) * nodeSize;
}

// The bits of the nodes in use from bit 'first', most significant bit first.
void HfsBTreeWriter::buildMap(uint64_t first, size_t bytes,
                              uint8_t *map) const {
  const uint64_t used = 1 + nodes.size() + mapNodes;

  for (size_t i = 0; i < bytes; ++i) {
    const uint64_t bit = first + 8 * static_cast<uint64_t>(i);

    if (bit + 8 <= used)
      map[i] = 0xff;
    else if (bit < used)
      map[i] = static_cast<uint8_t>(0xff00 >> (used - bit));
  }
}

void HfsBTreeWriter::buildHeader(std::vector<uint8_t> &node) const {
  uint8_t *header = &node[DescriptorSize];
  util::writeBE16(header, static_cast<uint16_t>(depth));
  util::writeBE32(header + 2, root);
  util::writeBE32(header + 6, static_cast<uint32_t>(getRecordCount()));
  util::writeBE32(header + 10, depth == 0 ? 0 : 1);
  util::writeBE32(header + 14, lastLeaf);
  util::writeBE16(header + 18, static_cast<uint16_t>(nodeSize));
  util::writeBE16(header + 20, static_cast<uint16_t>(maxKeyLength));
  util::writeBE32(header + 22, totalNodes);
  util::writeBE32(header + 26, static_cast<uint32_t>(
                                   totalNodes - 1 - nodes.size() - mapNodes));
  util::writeBE32(header + 32, static_cast<uint32_t>(ClumpSize));
  header[37] = keyCompare;
  util::writeBE32(header + 38, attributes);

  const size_t map = DescriptorSize + HeaderRecordSize + UserDataSize;
  const size_t mapBytes = nodeSize - 256;
  buildMap(0, mapBytes, &node[map]);
  const std::vector<size_t> starts = {
      DescriptorSize, DescriptorSize + HeaderRecordSize, map};
  const uint32_t firstMap =
      mapNodes ? static_cast<uint32_t>(1 + nodes.size()) : 0;
  finishNode(node, firstMap, 0, HeaderNode, 0, starts, map + mapBytes);
}

void HfsBTreeWriter::buildNode(uint64_t number,
                               std::vector<uint8_t> &out) const {
  out.assign(nodeSize, 0);

  if (number == 0) {
    buildHeader(out);
    return;
  }

  if (number > nodes.size()) {
    const uint64_t map = number - 1 - nodes.size();

    if (map >= mapNodes)
      return; // a free node

    const size_t mapBytes = nodeSize - 20;
    buildMap((nodeSize - 256) * 8 + map * (mapBytes * 8), mapBytes,
             &out[DescriptorSize]);
    finishNode(out,
               map + 1 < mapNodes ? static_cast<uint32_t>(number + 1) : 0, 0,
               MapNode, 0, {DescriptorSize}, DescriptorSize + mapBytes);
    return;
  }

  const Node &node = nodes[number - 1];
  std::vector<size_t> starts;
  size_t pos = DescriptorSize;

  for (size_t i = node.first; i < node.first + node.count; ++i) {
    starts.push_back(pos);

    if (node.height == 1) {
      const size_t size = offsets[i + 1] - offsets[i];
      memcpy(&out[pos], &records[offsets[i]], size);
      pos += size;
      continue;
    }

    // An index record: the first key of the child and its number.
    const size_t keyRecord = nodes[i].keyRecord;
    const size_t key = getKeyLength(keyRecord);
    const size_t size = getIndexRecordSize(keyRecord);
    memcpy(&out[pos], &records[offsets[keyRecord]], 2 + key);

    if (!(attributes & HfsTreeVariableIndexKeys))
      util::writeBE16(&out[pos], static_cast<uint16_t>(maxKeyLength));

    util::writeBE32(&out[pos + size - 4], static_cast<uint32_t>(i + 1));
    pos += size;
  }

  finishNode(out, node.forward, node.backward,
             node.height == 1 ? LeafNode : IndexNode, node.height, starts,
             pos);
}

bool HfsBTreeWriter::read(uint64_t offset, uint8_t *buffer, size_t count,
                          std::string &error) const {
  if (offset > size() || count > size() - offset) {
    error = "read outside of the B-tree";
    return false;
  }

  std::vector<uint8_t> node;

  while (count > 0) {
    const size_t inside = static_cast<size_t>(offset % nodeSize);
    const size_t part = std::min<size_t>(count, nodeSize - inside);
    buildNode(offset / nodeSize, node);
    memcpy(buffer, &node[inside], part);
    offset += part;
    buffer += part;
    count -= part;
  }

  return true;
}

} // namespace image
