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


#include "common/formats/archive/bom-reader.h"

#include <algorithm>

#include "common/base/util/bytes.h"

namespace archive {
namespace {

// Names of macOS have at most 255 characters of UTF-16.
const size_t MaxKeyLength = 4096;
// Limits what one path costs; Apple's records have a few dozen bytes.
const uint32_t MaxRecordSize = 1 << 16;
const size_t MaxPathLength = 1 << 16;

bool fail(std::string &error, const char *reason) {
  error = reason;
  return false;
}

} // unnamed namespace

BomReader::BomReader(const Source &source) : store(source) {}

bool BomReader::open(std::string &error) {
  paths.clear();
  sizes.clear();

  if (!store.open(1, error, true))
    return false;

  const uint32_t tree = store.findVariable("Paths");

  if (!tree)
    return fail(error, "the Bom has no paths");

  const uint32_t large = store.findVariable("Size64");

  return readPaths(tree, error) && (!large || readSizes(large, error));
}

bool BomReader::readPaths(uint32_t head, std::string &error) {
  BomTree tree;

  if (!store.readTree(head, MaxKeyLength, tree, error))
    return false;

  if (tree.inlineKeys)
    return fail(error, "wrong layout of the tree of the paths");

  paths.reserve(tree.entries.size());

  for (const BomTreeEntry &entry : tree.entries) {
    util::Bytes value;

    if (entry.key.size() < 6 || entry.key.back() ||
        !store.readBlock(entry.value, value, error) || value.size() != 8)
      return fail(error, "a path of the Bom is damaged");

    Path path;
    path.parent = util::readBE32(&entry.key[0]);
    path.number = util::readBE32(&value[0]);
    path.record = util::readBE32(&value[4]);
    path.name.assign(entry.key.begin() + 4, entry.key.end() - 1);
    paths.push_back(path);
  }

  return true;
}

bool BomReader::readSizes(uint32_t head, std::string &error) {
  BomTree tree;

  if (!store.readTree(head, 4, tree, error))
    return false;

  if (tree.inlineKeys)
    return fail(error, "wrong layout of the tree of the sizes");

  for (const BomTreeEntry &entry : tree.entries) {
    util::Bytes value;

    if (entry.key.size() != 4 ||
        !store.readBlock(entry.value, value, error) || value.size() != 8)
      return fail(error, "a size of the Bom is damaged");

    sizes[util::readBE32(&entry.key[0])] = util::readBE64(&value[0]);
  }

  return true;
}

bool BomReader::readRecord(uint32_t block, BomRecord &record,
                           std::string &error) const {
  const char *const damaged = "a record of the Bom is damaged";
  uint32_t size;
  util::Bytes data;

  if (!store.getBlockSize(block, size, error))
    return false;

  if (size < 4 || size > MaxRecordSize || !store.readBlock(block, data, error))
    return fail(error, damaged);

  size_t at = 0;
  const auto take = [&](size_t count, const uint8_t *&bytes) {
    if (count > data.size() - at)
      return false;
    bytes = data.data() + at;
    at += count;
    return true;
  };

  const uint8_t *p = data.data(); // there are at least 4 bytes
  record = BomRecord();
  take(4, p);
  record.type = p[0];
  record.flags = util::readBE16(p + 2);

  if (p[1] != 1 || record.type < BOM_FILE || record.type > BomDeviceType)
    return fail(error, damaged);

  if (data.size() == 4)
    return true;

  if (!take(19, p))
    return fail(error, damaged);

  record.mode = util::readBE16(p);
  record.uid = util::readBE32(p + 2);
  record.gid = util::readBE32(p + 6);
  record.mtime = util::readBE32(p + 10);
  record.size = util::readBE32(p + 14);

  if (record.type != BOM_DIRECTORY && (record.flags & 2)) {
    if (!take(4, p))
      return fail(error, damaged);

    record.checksum = util::readBE32(p);
  }

  if (record.type == BOM_SYMLINK) {
    if (!take(4, p))
      return fail(error, damaged);

    const uint32_t length = util::readBE32(p);

    if (!length || !take(length, p) || p[length - 1])
      return fail(error, damaged);

    record.target.assign(p, p + length - 1);
  }

  if (record.flags & 0xf000) {
    if (!take(5, p))
      return fail(error, damaged);

    for (uint32_t left = util::readBE32(p + 1); left; --left) {
      if (!take(16, p))
        return fail(error, damaged);

      const BomArch arch = {util::readBE32(p), util::readBE32(p + 4),
                            util::readBE32(p + 8), util::readBE32(p + 12)};
      record.archs.push_back(arch);
    }
  }

  const auto large = sizes.find(block);

  if (large != sizes.end())
    record.size = large->second;

  return true;
}

bool BomReader::walk(
    const std::function<void(const std::string &, const BomRecord &)> &visit,
    std::string &error) const {
  // The entries of one directory, and the length of its path.
  struct Level {
    size_t next, end, prefix;
  };

  const auto range = [this](uint32_t parent, size_t prefix) {
    const auto begin = std::lower_bound(
        paths.begin(), paths.end(), parent,
        [](const Path &path, uint32_t value) { return path.parent < value; });
    const auto end = std::upper_bound(
        begin, paths.end(), parent,
        [](uint32_t value, const Path &path) { return value < path.parent; });
    const Level level = {static_cast<size_t>(begin - paths.begin()),
                         static_cast<size_t>(end - paths.begin()), prefix};
    return level;
  };

  std::vector<char> seen(paths.size(), 0);
  std::vector<Level> levels(1, range(0, 0));
  std::string path;
  size_t visited = 0;
  // The depth below which the paths are not listed: entries beside "." at the
  // top, which one Bom of Apple has.
  size_t hidden = 0;

  while (!levels.empty()) {
    Level &level = levels.back();

    if (level.next == level.end) {
      levels.pop_back();
      continue;
    }

    const size_t index = level.next++;
    const Path &entry = paths[index];

    if (seen[index])
      return fail(error, "the paths of the Bom form a cycle");

    seen[index] = 1;
    ++visited;

    if (levels.size() == 1)
      hidden = entry.name != ".";

    path.resize(level.prefix);

    if (level.prefix)
      path += '/';

    path += entry.name;

    if (path.size() > MaxPathLength)
      return fail(error, "a path of the Bom is too long");

    if (!hidden) {
      BomRecord record;

      if (!readRecord(entry.record, record, error))
        return false;

      visit(path, record);
    }

    const Level below = range(entry.number, path.size());

    if (entry.number && below.next != below.end)
      levels.push_back(below);
  }

  if (visited != paths.size())
    return fail(error, "the Bom has paths without a directory");

  return true;
}

} // namespace archive
