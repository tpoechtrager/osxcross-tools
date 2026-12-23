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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_BTREE_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_BTREE_H

// The B-trees of APFS, read only: the object maps, the file-system tree of a
// volume and the extent tree of a sealed volume.
//
// Every node is checked when it is read: with a header its checksum,
// identifier, type, subtype and transaction; in a hashed tree its hash
// against the node above it, or for the root against the hash that the caller
// has. On the way down, the level of a child is that of its parent minus one,
// and its keys are between the key of its parent and the next one, so that a
// damaged tree can neither end in a loop nor hide records without an error.
//
// A tree and its cursors are used by one thread at a time, together with all
// other trees of the container: they share the node cache.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/crypto/crypto.h"
#include "common/formats/image/apfs/node-cache.h"
#include "common/formats/image/apfs/node.h"
#include "common/formats/image/apfs/object.h"

namespace image {
namespace apfs {

class ObjectMap;

const uint32_t MaxTreeLevels = 16;

// How to find and check a tree. Set what differs from the defaults.
struct TreeSource {
  TreeSource()
      : what("tree"), root(0), type(0), subtype(0), format(KEY_PAIR),
        map(nullptr), hashAlgorithm(crypto::UNKNOWN_HASH_ALGORITHM) {}

  const char *what; // for messages
  uint64_t root;    // the block of a physical tree, else the identifier
  uint32_t type; // of the root, with the storage, from the object that has it
  uint32_t subtype;
  KeyFormat format;
  ObjectMap *map; // for a virtual tree; must stay valid
  // For a hashed tree, else UNKNOWN_HASH_ALGORITHM and empty.
  crypto::HashAlgorithm hashAlgorithm;
  std::vector<uint8_t> rootHash;
};

class Tree {
public:
  Tree();

  Tree(const Tree &) = delete;
  Tree &operator=(const Tree &) = delete;

  // Reads and checks the root. The reader and the cache must stay valid. If
  // the tree is valid but of a kind that is not supported, 'unsupported' is
  // set to true.
  bool open(const ObjectReader &reader, NodeCache &cache,
            const TreeSource &source, bool &unsupported, std::string &error);

  // The numbers of the root node, which nothing checks.
  uint64_t recordCount() const { return records; }
  uint64_t nodeCount() const { return nodes; }

private:
  friend class Cursor;

  bool readNode(uint64_t id, bool root, uint32_t size,
                std::vector<uint8_t> &bytes, bool &noHeader,
                std::string &error) const;
  bool readRoot(std::vector<uint8_t> &bytes, bool &noHeader,
                std::string &error) const;
  bool parseInfo(const std::vector<uint8_t> &bytes, bool &unsupported,
                 std::string &error);
  bool checkHash(const std::vector<uint8_t> &bytes, const uint8_t *expected,
                 std::vector<uint8_t> &hash) const;
  // The child that record 'index' of an index node names.
  bool readChild(const Node &parent, uint32_t index, NodeRef &child,
                 std::string &error) const;
  bool fail(std::string &error, const std::string &reason) const;
  bool failHeader(std::string &error) const;

  const ObjectReader *reader;
  NodeCache *cache;
  uint32_t number; // in the cache
  TreeSource source;
  NodeLayout layout;
  uint32_t nodeSize;
  uint64_t records;
  uint64_t nodes;
  std::unique_ptr<crypto::Hasher> hasher;
  NodeRef root;
};

// A place in a tree. It keeps the nodes from the root to its leaf, so a seek
// that stays near the last one reads and searches only the lowest of them.
//
// If a method fails, the cursor is on no record; it can be used again.
class Cursor {
public:
  // The tree must be open and must stay valid.
  explicit Cursor(const Tree &tree);

  // Goes to the first record whose key is not below 'key'. If there is none,
  // valid() is false.
  bool seek(const Key &key, std::string &error);

  // Goes to the last record whose key is not above 'key', or if there is
  // none, valid() is false.
  bool seekLast(const Key &key, std::string &error);

  // Goes to the next record, which may be in another leaf. valid() is false
  // after the last one. The cursor must be on a record.
  bool next(std::string &error);

  bool valid() const { return onRecord; }

  // The record; valid() must be true. The pointers are valid until the cursor
  // moves. The bytes are only checked for what Key needs. Several records can
  // have the same Key if they differ in a name: the order of these names is
  // not checked, and they can be equal in a damaged image.
  Key key() const { return leaf().node->key(leaf().index); }
  const uint8_t *keyData(uint32_t &size) const {
    return leaf().node->keyData(leaf().index, size);
  }
  const uint8_t *valueData(uint32_t &size) const {
    return leaf().node->valueData(leaf().index, size);
  }

private:
  struct Step {
    Step() : index(0), limited(false) {}

    NodeRef node;
    uint32_t index; // the record on the way to the leaf
    // The key that follows the node in the nodes above it, if there is one.
    bool limited;
    Key limit;
  };

  const Step &leaf() const { return path[depth - 1]; }

  // Drops the nodes that 'key' is not below; at least the root stays.
  void ascend(const Key &key, bool last);
  // Reads the child at the record of the last step and adds a step for it.
  bool enter(std::string &error);
  // Goes down the first or the last records to a leaf.
  bool descend(bool last, std::string &error);
  bool nextLeaf(std::string &error);
  bool previousLeaf(std::string &error);

  const Tree &tree;
  Step path[MaxTreeLevels];
  uint32_t depth;
  bool onRecord;
  uint64_t leaves; // passed since the last seek
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_BTREE_H
