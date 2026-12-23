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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NODE_CACHE_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NODE_CACHE_H

// The nodes that were used last, shared by the trees of a container. It is
// used by one thread at a time.

#include <cstddef>
#include <cstdint>
#include <list>
#include <unordered_map>

#include "common/formats/image/apfs/node.h"

namespace image {
namespace apfs {

const size_t DefaultNodeCacheBytes = 64u << 20;

class NodeCache {
public:
  // Keeps nodes of up to 'limit' bytes together, and at least one node.
  explicit NodeCache(size_t limit = DefaultNodeCacheBytes)
      : limit(limit), used(0), trees(0) {}

  NodeCache(const NodeCache &) = delete;
  NodeCache &operator=(const NodeCache &) = delete;

  // A number for a tree, different from those of all other trees.
  uint32_t addTree() { return ++trees; }

  // The node with the number 'id' in the tree, or null.
  NodeRef find(uint32_t tree, uint64_t id);
  void insert(uint32_t tree, uint64_t id, const NodeRef &node);

  size_t usedBytes() const { return used; }

private:
  struct Name {
    uint32_t tree;
    uint64_t id;

    bool operator==(const Name &other) const {
      return tree == other.tree && id == other.id;
    }
  };

  struct NameHash {
    size_t operator()(const Name &name) const {
      const uint64_t product =
          (name.id ^ static_cast<uint64_t>(name.tree) << 48) *
          0x9e3779b97f4a7c15ull;
      return static_cast<size_t>(product >> 32);
    }
  };

  struct Entry {
    Name name;
    NodeRef node;
  };

  static size_t cost(const Node &node);

  size_t limit;
  size_t used;
  uint32_t trees;
  std::list<Entry> order; // the newest at the front
  std::unordered_map<Name, std::list<Entry>::iterator, NameHash> index;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NODE_CACHE_H
