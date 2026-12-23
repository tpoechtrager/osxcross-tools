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

#include "common/formats/image/apfs/btree.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "common/formats/image/apfs/object-map.h"

namespace image {
namespace apfs {

namespace {

enum TreeFlag {
  TREE_ALLOW_GHOSTS = 0x04,
  TREE_EPHEMERAL = 0x08,
  TREE_PHYSICAL = 0x10,
  TREE_NONPERSISTENT = 0x20,
  TREE_HASHED = 0x80,
  TREE_NO_HEADER = 0x100
};

const uint32_t KnownTreeFlags = 0x1ff;

} // unnamed namespace

Tree::Tree()
    : reader(nullptr), cache(nullptr), number(0), nodeSize(0), records(0),
      nodes(0) {}

bool Tree::fail(std::string &error, const std::string &reason) const {
  error = std::string("damaged ") + source.what + ": " + reason;
  return false;
}

bool Tree::failHeader(std::string &error) const {
  return fail(error, "a node with a header in a tree without them, or the "
                     "other way round");
}

bool Tree::open(const ObjectReader &reader, NodeCache &cache,
                const TreeSource &source, bool &unsupported,
                std::string &error) {
  this->reader = &reader;
  this->cache = &cache;
  this->source = source;
  number = cache.addTree();
  layout = NodeLayout();
  root.reset();
  hasher.reset();

  const uint32_t storage = source.type & StorageMask;

  if ((source.type & ObjectEncrypted) != 0) {
    unsupported = true;
    error = std::string("the ") + source.what + " is encrypted";
    return false;
  }

  if ((source.type & ObjectTypeMask) != OBJECT_BTREE ||
      (source.type & ~(ObjectTypeMask | StorageMask | ObjectNoHeader)) != 0 ||
      (storage != StoragePhysical && storage != StorageVirtual) ||
      (storage == StorageVirtual && source.map == nullptr))
    return fail(error, "wrong type");

  if (source.hashAlgorithm != crypto::UNKNOWN_HASH_ALGORITHM) {
    hasher = crypto::getBackend().createHasher(source.hashAlgorithm);
    layout.hashSize =
        static_cast<uint32_t>(crypto::getDigestSize(source.hashAlgorithm));

    if (source.rootHash.size() != layout.hashSize)
      return fail(error, "wrong size of the root hash");
  }

  std::vector<uint8_t> bytes;
  bool noHeader;

  if (!readRoot(bytes, noHeader, error) ||
      !parseInfo(bytes, unsupported, error))
    return false;

  if (noHeader != layout.noHeader)
    return failHeader(error);

  std::shared_ptr<Node> node = std::make_shared<Node>();

  if (hasher && !checkHash(bytes, source.rootHash.data(), node->hash))
    return fail(error, "the root does not match its hash");

  std::string reason;

  if (!node->parse(std::move(bytes), layout, /*root=*/true, reason))
    return fail(error, reason);

  if (node->level() >= MaxTreeLevels)
    return fail(error, "too many levels");

  root = node;
  return true;
}

// Reads a node and checks its header. Without a header it is only known to be
// at its place; the hash is checked by the caller.
bool Tree::readNode(uint64_t id, bool root, uint32_t size,
                    std::vector<uint8_t> &bytes, bool &noHeader,
                    std::string &error) const {
  const uint32_t storage = source.type & StorageMask;
  uint64_t block = id;
  noHeader = false;

  if (storage == StorageVirtual) {
    MappedObject object;
    std::string reason;

    if (!source.map->find(id, object, reason))
      return fail(error, reason);

    // The size of the root is known from here.
    if (size == 0)
      size = object.size;

    if (object.size != size || size > MaxBlockSize)
      return fail(error, "wrong size of a node");

    block = object.block;
    noHeader = object.noHeader;
  }

  if (!noHeader)
    return reader->readObject(source.what, block, size, id,
                              storage |
                                  (root ? OBJECT_BTREE : OBJECT_BTREE_NODE),
                              source.subtype, bytes, error);

  // Such a node has nothing but its hash.
  if (!hasher)
    return fail(error, "a node without a header and a hash");

  bytes.resize(size);
  std::string reason;

  if (!reader->read(block, 0, bytes.data(), size, reason)) {
    error = std::string("cannot read the ") + source.what + ": " + reason;
    return false;
  }

  return true;
}

bool Tree::readRoot(std::vector<uint8_t> &bytes, bool &noHeader,
                    std::string &error) const {
  if ((source.type & StorageMask) == StorageVirtual)
    return readNode(source.root, /*root=*/true, 0, bytes, noHeader, error);

  // Nothing but the root itself has the size of the nodes of a physical tree,
  // and that at its end: it is the size with which the checksum is right. It
  // is one block in all images that were seen.
  if (readNode(source.root, /*root=*/true, reader->blockSize(), bytes, noHeader,
               error))
    return true;

  std::string ignored;

  for (uint32_t size = 2 * reader->blockSize(); size <= MaxBlockSize;
       size += reader->blockSize()) {
    if (readNode(source.root, /*root=*/true, size, bytes, noHeader, ignored))
      return true;
  }

  return false;
}

bool Tree::parseInfo(const std::vector<uint8_t> &bytes, bool &unsupported,
                     std::string &error) {
  // A node has at least one block.
  const uint8_t *info = bytes.data() + bytes.size() - TreeInfoSize;
  const uint32_t flags = util::readLE32(info);
  nodeSize = util::readLE32(info + 4);
  layout.format = source.format;
  layout.keySize = util::readLE32(info + 8);
  layout.valueSize = util::readLE32(info + 12);
  layout.noHeader = (flags & TREE_NO_HEADER) != 0;
  records = util::readLE64(info + 24);
  nodes = util::readLE64(info + 32);

  const bool physical = (source.type & StorageMask) == StoragePhysical;

  if ((flags & ~KnownTreeFlags) != 0) {
    unsupported = true;
    error = std::string("the ") + source.what + " has unknown flags";
    return false;
  }

  if ((flags & (TREE_EPHEMERAL | TREE_NONPERSISTENT)) != 0 ||
      ((flags & TREE_PHYSICAL) != 0) != physical)
    return fail(error, "its flags do not match its type");

  if (((flags & TREE_HASHED) != 0) != static_cast<bool>(hasher))
    return fail(error, hasher ? "it has no hashes" : "unexpected hashes");

  // No such tree was seen, so it is not known what the numbers of its
  // children mean.
  if (hasher && physical) {
    unsupported = true;
    error = std::string("the ") + source.what +
            " is hashed and physical, which is not supported";
    return false;
  }

  if (nodeSize != bytes.size())
    return fail(error, "wrong size of a node");

  if (layout.keySize > nodeSize || layout.valueSize > nodeSize ||
      (source.format == KEY_PAIR ? layout.keySize != 16 : layout.keySize != 0))
    return fail(error, "wrong size of the keys or values");

  return true;
}

bool Tree::checkHash(const std::vector<uint8_t> &bytes, const uint8_t *expected,
                     std::vector<uint8_t> &hash) const {
  hash.resize(layout.hashSize);
  hasher->update(bytes.data(), bytes.size());
  hasher->finish(hash.data());
  return memcmp(hash.data(), expected, hash.size()) == 0;
}

bool Tree::readChild(const Node &parent, uint32_t index, NodeRef &child,
                     std::string &error) const {
  uint32_t valueSize;
  const uint8_t *value = parent.valueData(index, valueSize);
  uint64_t id = util::readLE64(value);

  // In a hashed tree the number counts from the identifier of the root (as
  // measured; the reference calls it the identifier of the child).
  if (hasher) {
    if (id == 0 || id > UINT64_MAX - source.root)
      return fail(error, "invalid number of a child");

    id += source.root;
  }

  child = cache->find(number, id);

  if (!child) {
    std::vector<uint8_t> bytes;

    bool noHeader;

    if (!readNode(id, /*root=*/false, nodeSize, bytes, noHeader, error))
      return false;

    if (noHeader != layout.noHeader)
      return failHeader(error);

    std::shared_ptr<Node> node = std::make_shared<Node>();

    if (hasher && !checkHash(bytes, value + 8, node->hash))
      return fail(error, "a node does not match its hash");

    std::string reason;

    if (!node->parse(std::move(bytes), layout, /*root=*/false, reason))
      return fail(error, reason);

    cache->insert(number, id, node);
    child = node;
  } else if (hasher &&
             memcmp(child->hash.data(), value + 8, child->hash.size()) != 0) {
    // Another node named this child before, with the right hash.
    return fail(error, "a node does not match its hash");
  }

  if (child->level() + 1 != parent.level())
    return fail(error, "wrong level of a node");

  return true;
}

Cursor::Cursor(const Tree &tree)
    : tree(tree), depth(1), onRecord(false), leaves(0) {
  path[0].node = tree.root;
}

void Cursor::ascend(const Key &key, bool last) {
  // A record equal to the first key of a node can also be before the node,
  // and one equal to its limit after it.
  while (depth > 1) {
    const Step &step = path[depth - 1];
    const Key first = step.node->key(0);

    if ((last ? !(key < first) : first < key) &&
        (!step.limited || key < step.limit))
      return;

    path[--depth].node.reset();
  }
}

bool Cursor::enter(std::string &error) {
  const Step &parent = path[depth - 1];
  Step &step = path[depth];

  if (!tree.readChild(*parent.node, parent.index, step.node, error))
    return false;

  step.limited = parent.limited;
  step.limit = parent.limit;

  if (parent.index + 1 < parent.node->count()) {
    step.limited = true;
    step.limit = parent.node->key(parent.index + 1);
  }

  // A leaf below an index node has at least one record.
  const Key last = step.node->key(step.node->count() - 1);

  if (step.node->key(0) < parent.node->key(parent.index) ||
      (step.limited && (step.limit < last ||
                        (step.limit == last && tree.layout.isUnique(last)))))
    return tree.fail(error, "the keys of two nodes are not in order");

  step.index = 0;
  depth++;
  return true;
}

bool Cursor::descend(bool last, std::string &error) {
  while (leaf().node->level() != 0) {
    if (!enter(error))
      return false;

    if (last)
      path[depth - 1].index = path[depth - 1].node->count() - 1;
  }

  return true;
}

bool Cursor::seek(const Key &key, std::string &error) {
  onRecord = false;
  leaves = 0;
  ascend(key, /*last=*/false);

  while (leaf().node->level() != 0) {
    Step &step = path[depth - 1];
    const uint32_t below = step.node->countBelow(key);

    // The first record can be at the end of the child in front of an equal
    // key, but not if no other record has the key.
    if (below < step.node->count() && step.node->key(below) == key &&
        tree.layout.isUnique(key))
      step.index = below;
    else
      step.index = below == 0 ? 0 : below - 1;

    if (!enter(error))
      return false;
  }

  Step &step = path[depth - 1];
  step.index = step.node->countBelow(key);

  if (step.index == step.node->count())
    return nextLeaf(error);

  onRecord = true;
  return true;
}

bool Cursor::seekLast(const Key &key, std::string &error) {
  onRecord = false;
  leaves = 0;
  ascend(key, /*last=*/true);

  while (true) {
    Step &step = path[depth - 1];
    const uint32_t notAbove = step.node->countNotAbove(key);

    if (notAbove == 0) {
      // The key is between that of the index node and the first one of this
      // node, or in front of the tree.
      return previousLeaf(error);
    }

    step.index = notAbove - 1;

    if (step.node->level() == 0)
      break;

    if (!enter(error))
      return false;
  }

  onRecord = true;
  return true;
}

bool Cursor::next(std::string &error) {
  Step &step = path[depth - 1];

  if (++step.index < step.node->count())
    return true;

  onRecord = false;
  return nextLeaf(error);
}

bool Cursor::nextLeaf(std::string &error) {
  // Index nodes that repeat a key that is not unique could name one leaf many
  // times.
  if (++leaves > tree.reader->blockCount())
    return tree.fail(error, "more nodes than the container has blocks");

  uint32_t level = depth;

  while (level > 1 &&
         path[level - 2].index + 1 >= path[level - 2].node->count())
    level--;

  if (level <= 1)
    return true;

  while (depth >= level)
    path[--depth].node.reset();

  path[depth - 1].index++;

  if (!descend(/*last=*/false, error))
    return false;

  onRecord = true;
  return true;
}

bool Cursor::previousLeaf(std::string &error) {
  uint32_t level = depth;

  while (level > 1 && path[level - 2].index == 0)
    level--;

  if (level <= 1)
    return true;

  while (depth >= level)
    path[--depth].node.reset();

  path[depth - 1].index--;

  if (!descend(/*last=*/true, error))
    return false;

  onRecord = true;
  return true;
}

} // namespace apfs
} // namespace image
