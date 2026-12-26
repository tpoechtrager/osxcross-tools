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

#include "common/tests/harness/bom-reader.h"

#include <cstdio>
#include <cstring>

#include "common/base/util/bytes.h"

namespace harness {
namespace {

class Reader {
public:
  Reader(const std::vector<uint8_t> &file, std::string &error)
      : file(file), error(error) {}

  bool read(BomContents &bom) {
    if (file.size() < 512 || std::memcmp(file.data(), "BOMStore", 8) ||
        util::readBE32(&file[8]) != 1)
      return fail("not a Bom");
    tableOffset = util::readBE32(&file[16]);
    const uint32_t tableLength = util::readBE32(&file[20]);
    if (tableOffset > file.size() || tableLength > file.size() - tableOffset ||
        tableLength < 4)
      return fail("block table outside of the file");
    blockCount = util::readBE32(&file[tableOffset]);
    if (!blockCount || blockCount > (tableLength - 4) / 8)
      return fail("block count");

    std::map<std::string, uint32_t> variables;
    Block info;
    if (!readVariables(variables, bom) || !variables.count("BomInfo") ||
        !variables.count("Paths"))
      return fail("variables");
    if (!block(variables["BomInfo"], info) || info.size() < 12 ||
        util::readBE32(&info[0]) != 1 ||
        info.size() != 12 + 16 * uint64_t(util::readBE32(&info[8])))
      return fail("BomInfo");
    bom.pathCount = util::readBE32(&info[4]);
    for (size_t at = 12; at < info.size(); at += 16)
      bom.totals.push_back(std::make_pair(util::readBE32(&info[at]),
                                          util::readBE32(&info[at + 8])));

    std::map<uint32_t, uint64_t> largeSizes;
    unsigned depth = 0;
    if (variables.count("Size64")) {
      std::vector<Entry> entries;
      if (!tree(variables["Size64"], depth, entries))
        return false;
      for (const Entry &entry : entries) {
        Block key, value;
        if (!block(entry.first, key) || !block(entry.second, value) ||
            key.size() != 4 || value.size() != 8)
          return fail("Size64");
        largeSizes[util::readBE32(&key[0])] = util::readBE64(&value[0]);
      }
    }

    if (!readPaths(variables["Paths"], largeSizes, bom))
      return false;
    if (variables.count("HLIndex") && !readLinks(variables["HLIndex"], bom))
      return false;
    if (variables.count("VIndex")) {
      Block index;
      std::vector<Entry> entries;
      if (!block(variables["VIndex"], index) || index.size() != 13 ||
          !tree(util::readBE32(&index[4]), depth, entries) || !entries.empty())
        return fail("VIndex");
    }
    return true;
  }

private:
  typedef std::pair<uint32_t, uint32_t> Entry; // blocks of key and value
  typedef std::vector<uint8_t> Block;

  // Keeps the first reason.
  bool fail(const char *reason) {
    if (error.empty())
      error = reason;
    return false;
  }

  bool block(uint32_t number, Block &bytes) {
    if (!number || number >= blockCount)
      return fail("block number");
    const uint8_t *range = &file[tableOffset + 4 + 8 * number];
    const uint32_t offset = util::readBE32(range);
    const uint32_t length = util::readBE32(range + 4);
    if (offset > file.size() || length > file.size() - offset)
      return fail("block outside of the file");
    bytes.assign(file.begin() + offset, file.begin() + offset + length);
    return true;
  }

  bool readVariables(std::map<std::string, uint32_t> &variables,
                     BomContents &bom) {
    const uint32_t offset = util::readBE32(&file[24]);
    const uint32_t length = util::readBE32(&file[28]);
    if (offset > file.size() || length > file.size() - offset || length < 4)
      return fail("variables outside of the file");
    const size_t end = size_t(offset) + length;
    size_t at = offset + 4;
    for (uint32_t i = 0; i < util::readBE32(&file[offset]); ++i) {
      if (at + 5 > end || at + 5 + file[at + 4] > end)
        return fail("variables");
      const std::string name(file.begin() + at + 5,
                             file.begin() + at + 5 + file[at + 4]);
      variables[name] = util::readBE32(&file[at]);
      bom.variables.push_back(name);
      at += 5 + name.size();
    }
    return true;
  }

  // The entries of a tree in order. 'depth' is the number of levels.
  bool tree(uint32_t head, unsigned &depth, std::vector<Entry> &entries) {
    Block bytes;
    if (!block(head, bytes) || bytes.size() != 21 ||
        std::memcmp(bytes.data(), "tree", 4))
      return fail("tree head");
    Walk state = {util::readBE32(&bytes[12]), 0, 0, 0, 0};
    if (!walk(util::readBE32(&bytes[8]), 1, state, entries))
      return false;
    depth = state.depth;
    if (state.expectedLeaf || entries.size() != util::readBE32(&bytes[16]))
      return fail("tree count");
    return true;
  }

  struct Walk {
    uint32_t nodeSize;
    size_t nodes;
    unsigned depth;
    uint32_t previousLeaf;
    uint32_t expectedLeaf;
  };

  bool walk(uint32_t number, unsigned level, Walk &state,
            std::vector<Entry> &entries) {
    Block bytes;
    if (++state.nodes > blockCount || level > 16)
      return fail("cycle in a tree");
    if (!block(number, bytes) || bytes.size() != state.nodeSize ||
        bytes.size() < 16)
      return fail("node size");
    const bool leaf = util::readBE16(&bytes[0]) == 1;
    const size_t keys = util::readBE16(&bytes[2]);
    if (12 + 8 * keys + (leaf ? 0 : 4) > bytes.size())
      return fail("node count");

    if (leaf) {
      if ((state.depth && state.depth != level) ||
          (state.expectedLeaf && state.expectedLeaf != number) ||
          util::readBE32(&bytes[8]) != state.previousLeaf)
        return fail("leaf chain");
      state.depth = level;
      state.previousLeaf = number;
      state.expectedLeaf = util::readBE32(&bytes[4]);
      for (size_t i = 0; i < keys; ++i)
        entries.push_back(Entry(util::readBE32(&bytes[16 + 8 * i]),
                                util::readBE32(&bytes[12 + 8 * i])));
      return true;
    }
    for (size_t i = 0; i <= keys; ++i) {
      if (!walk(util::readBE32(&bytes[12 + 8 * i]), level + 1, state, entries))
        return false;
      if (i < keys &&
          (entries.empty() ||
           entries.back().first != util::readBE32(&bytes[16 + 8 * i])))
        return fail("separator is not the last key");
    }
    return true;
  }

  static bool take(const Block &record, size_t &at, size_t size,
                   const uint8_t *&bytes) {
    if (size > record.size() - at)
      return false;
    bytes = record.data() + at;
    at += size;
    return true;
  }

  bool readRecord(BomPath &path) {
    const Block &r = path.record;
    size_t at = 0;
    const uint8_t *p;
    if (!take(r, at, 4, p) || p[1] != 1)
      return fail("record");
    path.type = p[0];
    path.flags = util::readBE16(p + 2);
    if (r.size() == 4)
      return true;
    if (!take(r, at, 19, p) || p[18] != 1)
      return fail("record");
    path.mode = util::readBE16(p);
    path.uid = util::readBE32(p + 2);
    path.gid = util::readBE32(p + 6);
    path.mtime = util::readBE32(p + 10);
    path.size = util::readBE32(p + 14);
    if (path.type != 2 && (path.flags & 2)) {
      if (!take(r, at, 4, p))
        return fail("record without checksum");
      path.checksum = util::readBE32(p);
    }
    if (path.type == 3) {
      if (!take(r, at, 4, p))
        return fail("link target");
      const uint32_t size = util::readBE32(p);
      if (!size || !take(r, at, size, p))
        return fail("link target");
      path.target.assign(p, p + size - 1);
    }
    if (path.flags & 0xf000) {
      if (!take(r, at, 5, p) || p[0] != 1)
        return fail("architectures");
      for (uint32_t i = util::readBE32(p + 1); i > 0; --i) {
        if (!take(r, at, 16, p))
          return fail("architectures");
        const BomPath::Arch arch = {util::readBE32(p), util::readBE32(p + 4),
                                    util::readBE32(p + 8),
                                    util::readBE32(p + 12)};
        path.archs.push_back(arch);
      }
    }
    if (!take(r, at, 8, p) || at != r.size())
      return fail("end of the record");
    return true;
  }

  bool readPaths(uint32_t head,
                 const std::map<uint32_t, uint64_t> &largeSizes,
                 BomContents &bom) {
    std::vector<Entry> entries;
    if (!tree(head, bom.pathTreeDepth, entries))
      return false;
    // The paths of each directory, with their numbers.
    std::map<uint32_t, std::vector<std::pair<uint32_t, BomPath>>> children;
    std::pair<uint32_t, std::string> previous;
    bool first = true;
    for (const Entry &entry : entries) {
      Block key, value;
      if (!block(entry.first, key) || !block(entry.second, value) ||
          key.size() < 5 || key.back() || value.size() != 8)
        return fail("path");
      const std::pair<uint32_t, std::string> current(
          util::readBE32(&key[0]), std::string(key.begin() + 4, key.end() - 1));
      if (!first && !(previous < current))
        return fail("order of the paths");
      first = false;
      previous = current;
      BomPath path;
      path.path = current.second;
      path.recordBlock = util::readBE32(&value[4]);
      if (!block(path.recordBlock, path.record) || !readRecord(path))
        return false;
      const auto large = largeSizes.find(path.recordBlock);
      if (large != largeSizes.end())
        path.size = large->second;
      children[current.first].push_back(
          std::make_pair(util::readBE32(&value[0]), path));
    }

    std::vector<std::pair<uint32_t, BomPath>> stack;
    auto push = [&](uint32_t parent, const std::string &prefix) {
      const auto found = children.find(parent);
      if (found == children.end())
        return;
      for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
        stack.push_back(*it);
        if (!prefix.empty())
          stack.back().second.path = prefix + '/' + it->second.path;
      }
      children.erase(found);
    };
    push(0, std::string());
    while (!stack.empty()) {
      const std::pair<uint32_t, BomPath> next = stack.back();
      stack.pop_back();
      bom.paths.push_back(next.second);
      push(next.first, next.second.path);
    }
    return children.empty() ? true : fail("paths without a directory");
  }

  bool readLinks(uint32_t head, BomContents &bom) {
    unsigned depth;
    std::vector<Entry> entries;
    if (!tree(head, depth, entries))
      return false;
    uint32_t previous = 0;
    for (const Entry &entry : entries) {
      Block key, value;
      std::vector<Entry> names;
      if (!block(entry.first, key) || !block(entry.second, value) ||
          key.size() != 4 || value.size() != 4 ||
          util::readBE32(&key[0]) <= previous ||
          !tree(util::readBE32(&value[0]), depth, names))
        return fail("HLIndex");
      previous = util::readBE32(&key[0]);
      std::vector<std::string> &paths = bom.links[previous];
      for (const Entry &name : names) {
        Block path;
        if (!block(name.first, path) || path.size() < 2 || path.back())
          return fail("hard link name");
        paths.push_back(std::string(path.begin(), path.end() - 1));
        if (paths.size() > 1 && !(paths[paths.size() - 2] < paths.back()))
          return fail("order of hard links");
      }
    }
    return true;
  }

  const std::vector<uint8_t> &file;
  std::string &error;
  uint32_t tableOffset = 0, blockCount = 0;
};

} // unnamed namespace

bool readBom(const std::vector<uint8_t> &file, BomContents &bom,
             std::string &error) {
  bom = BomContents();
  error.clear();
  return Reader(file, error).read(bom);
}

std::string listBom(const BomContents &bom) {
  std::string text;
  for (const BomPath &path : bom.paths) {
    text += path.path;
    if (path.record.size() > 4) {
      char fields[96];
      std::snprintf(fields, sizeof(fields), "\t%o\t%d/%d", path.mode,
                    static_cast<int32_t>(path.uid),
                    static_cast<int32_t>(path.gid));
      text += fields;
      if (path.type == 1 || path.type == 3) {
        std::snprintf(fields, sizeof(fields), "\t%llu\t%u",
                      static_cast<unsigned long long>(path.size),
                      path.checksum);
        text += fields;
      }
      if (path.type == 3)
        text += '\t' + path.target;
    }
    text += '\n';
  }
  return text;
}

} // namespace harness
