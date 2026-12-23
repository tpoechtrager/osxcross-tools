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

#include "common/formats/image/hfsplus.h"

#include <algorithm>
#include <cstring>
#include <set>

#include "common/base/util/bytes.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/lzvn.h"
#include "common/formats/compress/zlib.h"

namespace image {

namespace {

const uint32_t RootParentId = 1;
const uint32_t RootFolderId = 2;
const uint32_t CatalogFileId = 4;
const uint32_t AttributesFileId = 8;
// Seconds between 1904-01-01 and 1970-01-01.
const int64_t HfsEpochOffset = 2082844800;
const size_t MaxDepth = 256;
// The largest symbolic link target and decmpfs attribute that are read.
const size_t MaxLinkSize = 4096;
const size_t MaxInlineSize = 1u << 20;
// The largest content of a file with data in the attribute (zlib expands by
// at most about 1000, and the attribute is at most 4 KiB).
const uint64_t MaxInlineContent = 16u << 20;
const uint32_t CompressedBlockSize = 65536;
const uint32_t UfCompressed = 0x20;
const uint32_t TypeFolder = 1;
const uint32_t TypeFile = 2;

// UTF-16 units to UTF-8; an unpaired surrogate becomes U+FFFD. The '/' of
// an HFS+ name is the ':' that the POSIX layer shows (and the other way
// round, which no name has).
std::string toUtf8(const std::vector<uint16_t> &units) {
  std::string out;

  for (size_t i = 0; i < units.size(); i++) {
    uint32_t c = units[i];

    if (c == '/')
      c = ':';

    if (c >= 0xd800 && c < 0xdc00 && i + 1 < units.size() &&
        units[i + 1] >= 0xdc00 && units[i + 1] < 0xe000) {
      c = 0x10000 + ((c - 0xd800) << 10) + (units[i + 1] - 0xdc00);
      i++;
    } else if (c >= 0xd800 && c < 0xe000) {
      c = 0xfffd;
    }

    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xc0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xe0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (c & 0x3f));
    } else {
      out += static_cast<char>(0xf0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (c & 0x3f));
    }
  }

  return out;
}

std::vector<uint16_t> ascii16(const char *text) {
  std::vector<uint16_t> units;

  for (; *text; text++)
    units.push_back(static_cast<uint8_t>(*text));

  return units;
}

// The name of the directory of the inodes: four zero characters and text.
std::vector<uint16_t> inodeDirectoryName() {
  std::vector<uint16_t> name(4, 0);
  const std::vector<uint16_t> text = ascii16("HFS+ Private Data");
  name.insert(name.end(), text.begin(), text.end());
  return name;
}

// The directory of the directories that have hard links.
std::vector<uint16_t> directoryInodeDirectoryName() {
  return ascii16(".HFS+ Private Directory Data\r");
}

// A file record that is a hard link of a directory: the flag of a link
// chain, and the type and creator of an alias. An alias file that the Finder
// made does not have the flag.
bool isDirectoryLink(const std::vector<uint8_t> &record) {
  return record.size() >= 248 && (util::readBE16(record.data() + 2) & 0x20) &&
         memcmp(record.data() + 48, "fdrp", 4) == 0 &&
         memcmp(record.data() + 52, "MACS", 4) == 0;
}

// The attributes of the folder record 'record' (at least 88 bytes).
void fillFolder(const uint8_t *record, const std::string &path,
                HfsEntry &entry) {
  entry.path = path;
  entry.type = HfsEntry::DIRECTORY;
  entry.fileId = util::readBE32(record + 8);
  entry.uid = util::readBE32(record + 32);
  entry.gid = util::readBE32(record + 36);
  const uint32_t fileMode = util::readBE16(record + 42);
  entry.hasPermissions = fileMode != 0;
  entry.mode = entry.hasPermissions ? fileMode : (040000 | 0755);
  const uint32_t modified = util::readBE32(record + 16);
  entry.mtime = modified == 0 ? 0 : static_cast<int64_t>(modified) -
                                        HfsEpochOffset;
}

struct Fork {
  Fork() : logicalSize(0), totalBlocks(0) {
    memset(extents, 0, sizeof(extents));
  }

  uint64_t logicalSize;
  uint32_t totalBlocks;
  HfsExtent extents[8];
};

Fork parseFork(const uint8_t *p) {
  Fork fork;
  fork.logicalSize = util::readBE64(p);
  fork.totalBlocks = util::readBE32(p + 12);

  for (int i = 0; i < 8; i++) {
    fork.extents[i].start = util::readBE32(p + 16 + 8 * i);
    fork.extents[i].count = util::readBE32(p + 20 + 8 * i);
  }

  return fork;
}

// Reads ranges of forks: the extents are in units of allocation blocks of
// the volume.
struct ForkReader {
  ForkReader() : disk(nullptr), base(0), blockSize(0) {}

  bool read(const std::vector<HfsExtent> &extents, uint64_t forkSize,
            uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const {
    if (offset > forkSize || size > forkSize - offset) {
      error = "read beyond the end of a fork";
      return false;
    }

    uint64_t covered = 0;

    for (size_t i = 0; i < extents.size() && size > 0; i++) {
      const uint64_t length = extents[i].count * blockSize;

      if (offset < covered + length) {
        const uint64_t inside = offset - covered;
        const size_t part = static_cast<size_t>(
            std::min<uint64_t>(size, length - inside));
        const uint64_t at = base + extents[i].start * blockSize + inside;

        if (!disk->read(at, buffer, part, error))
          return false;

        buffer += part;
        offset += part;
        size -= part;
      }

      covered += length;
    }

    if (size > 0) {
      error = "the extents of a fork are shorter than its size";
      return false;
    }

    return true;
  }

  const archive::Source *disk;
  uint64_t base;
  uint32_t blockSize;
};

// A node of a B-tree with its records.
struct Node {
  Node() : kind(0), records(0) {}

  std::vector<uint8_t> data;
  int kind; // -1 leaf, 0 index, 1 header, 2 map
  uint32_t next;
  uint32_t records;

  // The bytes of record 'i' (the key length field first); false if the
  // offsets of the node are invalid.
  bool record(uint32_t i, const uint8_t *&p, size_t &length) const {
    const size_t size = data.size();

    if (i >= records)
      return false;

    const uint32_t first = util::readBE16(data.data() + size - 2 * (i + 1));
    const uint32_t end = util::readBE16(data.data() + size - 2 * (i + 2));

    if (first < 14 || end < first || end > size - 2 * (records + 1))
      return false;

    p = data.data() + first;
    length = end - first;
    return true;
  }
};

typedef int (*CompareFunction)(const void *, const uint8_t *, size_t);

// A B-tree of the volume: catalog, extents overflow or attributes.
class BTree {
public:
  BTree()
      : reader(nullptr), forkSize(0), nodeSize(0), root(0), firstLeaf(0),
        totalNodes(0), depth(0) {}

  bool open(const ForkReader &forkReader,
            const std::vector<HfsExtent> &forkExtents, uint64_t size,
            std::string &error) {
    reader = &forkReader;
    extents = forkExtents;
    forkSize = size;
    uint8_t head[512];

    if (forkSize < sizeof(head) ||
        !reader->read(extents, forkSize, 0, head, sizeof(head), error))
      return fail(error, "invalid B-tree");

    nodeSize = util::readBE16(head + 14 + 18);
    depth = util::readBE16(head + 14);
    root = util::readBE32(head + 14 + 2);
    firstLeaf = util::readBE32(head + 14 + 10);
    totalNodes = util::readBE32(head + 14 + 22);

    if (nodeSize < 512 || nodeSize > 32768 || (nodeSize & (nodeSize - 1)) ||
        head[8] != 1 || depth > 16 ||
        static_cast<uint64_t>(totalNodes) * nodeSize > forkSize)
      return fail(error, "invalid B-tree");

    return true;
  }

  bool empty() const { return root == 0; }

  bool readNode(uint32_t number, Node &node, std::string &error) const {
    if (number >= totalNodes) {
      error = "B-tree node out of range";
      return false;
    }

    node.data.resize(nodeSize);

    if (!reader->read(extents, forkSize,
                      static_cast<uint64_t>(number) * nodeSize,
                      node.data.data(), nodeSize, error))
      return false;

    node.kind = static_cast<int8_t>(node.data[8]);
    node.next = util::readBE32(node.data.data());
    node.records = util::readBE16(node.data.data() + 10);

    if (node.records * 2u + 14 > nodeSize) {
      error = "invalid B-tree node";
      return false;
    }

    return true;
  }

  // Calls 'visit' with the key (after the length field) and the data of the
  // records whose key is not less than the search key, in order, until it
  // returns false. 'compare' returns the order of a key against the search
  // key.
  template <class Compare, class Visit>
  bool scan(const Compare &compare, const Visit &visit, std::string &error) {
    if (root == 0)
      return true;

    Node node;
    uint32_t number = root;

    for (uint32_t level = 0; level <= depth + 1; level++) {
      if (!readNode(number, node, error))
        return false;

      if (node.kind == -1)
        break;

      if (node.kind != 0) {
        error = "invalid B-tree node";
        return false;
      }

      // The last key that is not greater than the search key, or the first.
      int chosen = -1;
      uint32_t child = 0;

      for (uint32_t i = 0; i < node.records; i++) {
        const uint8_t *p;
        size_t length;

        if (!node.record(i, p, length) || length < 8) {
          error = "invalid B-tree node";
          return false;
        }

        const size_t keyLength = util::readBE16(p);
        const size_t dataAt = (2 + keyLength + 1) & ~static_cast<size_t>(1);

        if (dataAt + 4 > length) {
          error = "invalid B-tree node";
          return false;
        }

        if (chosen >= 0 && compare(p + 2, keyLength) > 0)
          break;

        chosen = static_cast<int>(i);
        child = util::readBE32(p + dataAt);
      }

      if (chosen < 0) {
        error = "empty B-tree index node";
        return false;
      }

      number = child;
    }

    if (node.kind != -1) {
      error = "B-tree is deeper than its header says";
      return false;
    }

    // The leaves, from the one where the search ended.
    for (uint32_t count = 0;; count++) {
      for (uint32_t i = 0; i < node.records; i++) {
        const uint8_t *p;
        size_t length;

        if (!node.record(i, p, length) || length < 2) {
          error = "invalid B-tree node";
          return false;
        }

        const size_t keyLength = util::readBE16(p);
        const size_t dataAt = (2 + keyLength + 1) & ~static_cast<size_t>(1);

        if (dataAt > length) {
          error = "invalid B-tree node";
          return false;
        }

        if (compare(p + 2, keyLength) < 0)
          continue;

        if (!visit(p + 2, keyLength, p + dataAt, length - dataAt))
          return true;
      }

      if (node.next == 0 || count > totalNodes)
        return true;

      if (!readNode(node.next, node, error))
        return false;

      if (node.kind != -1) {
        error = "invalid B-tree leaf chain";
        return false;
      }
    }
  }

private:
  bool fail(std::string &error, const char *text) const {
    error = text;
    return false;
  }

  const ForkReader *reader;
  std::vector<HfsExtent> extents;
  uint64_t forkSize;

public:
  uint32_t nodeSize;
  uint32_t root;
  uint32_t firstLeaf;
  uint32_t totalNodes;
  uint32_t depth;
};

// The order of the names of a catalog key: the code units (HFSX), or with
// the ASCII letters folded together (HFS+, whose full case folding table
// is not needed: only names of ASCII digits and letters are searched for).
int compareNames(const uint8_t *name, size_t units,
                 const std::vector<uint16_t> &search, bool binary) {
  const size_t common = std::min(units, search.size());

  for (size_t i = 0; i < common; i++) {
    uint32_t a = util::readBE16(name + 2 * i);
    uint32_t b = search[i];

    if (!binary) {
      if (a >= 'A' && a <= 'Z')
        a += 32;

      if (b >= 'A' && b <= 'Z')
        b += 32;
    }

    if (a != b)
      return a < b ? -1 : 1;
  }

  if (units == search.size())
    return 0;

  return units < search.size() ? -1 : 1;
}

struct CatalogSearch {
  uint32_t parent;
  std::vector<uint16_t> name;
  bool binary;

  int operator()(const uint8_t *key, size_t length) const {
    if (length < 6)
      return 1;

    const uint32_t keyParent = util::readBE32(key);

    if (keyParent != parent)
      return keyParent < parent ? -1 : 1;

    const size_t units = util::readBE16(key + 4);

    if (6 + units * 2 > length)
      return 1;

    return compareNames(key + 6, units, name, binary);
  }
};

struct ExtentsSearch {
  uint32_t fileId;
  uint8_t forkType;
  uint32_t startBlock;

  int operator()(const uint8_t *key, size_t length) const {
    if (length < 10)
      return 1;

    const uint32_t keyFile = util::readBE32(key + 2);

    if (keyFile != fileId)
      return keyFile < fileId ? -1 : 1;

    if (key[0] != forkType)
      return key[0] < forkType ? -1 : 1;

    const uint32_t start = util::readBE32(key + 6);

    if (start != startBlock)
      return start < startBlock ? -1 : 1;

    return 0;
  }
};

// The first attribute of a file in the order of the tree.
struct AttributeSearch {
  uint32_t fileId;

  int operator()(const uint8_t *key, size_t length) const {
    if (length < 12)
      return 1;

    const uint32_t keyFile = util::readBE32(key + 2);

    if (keyFile != fileId)
      return keyFile < fileId ? -1 : 1;

    // The search has the empty name and start block 0.
    if (util::readBE16(key + 10) != 0)
      return 1;

    const uint32_t start = util::readBE32(key + 6);
    return start == 0 ? 0 : 1;
  }
};

// One entry of a directory, as the catalog has it.
struct Child {
  std::vector<uint16_t> name;
  uint32_t type;
  std::vector<uint8_t> record;
};

} // unnamed namespace

struct HfsVolume::Impl {
  Impl()
      : disk(nullptr), blockSize(0), totalBlocks(0), hfsx(false),
        attributes(false), privateDirectory(0), directoryInodes(0),
        linkedEntries(0), maxLinkedEntries(0) {}

  bool readCompressedFork(const HfsEntry &entry, uint64_t offset,
                          uint8_t *buffer, size_t size,
                          std::string &error) const;
  bool readFork(const HfsEntry &entry, uint64_t offset, uint8_t *buffer,
                size_t size, std::string &error) const;
  bool completeExtents(const Fork &fork, uint32_t fileId, uint8_t forkType,
                       std::vector<HfsExtent> &out, std::string &error);
  bool listChildren(uint32_t parent, std::vector<Child> &children,
                    std::string &error);
  bool findRecord(uint32_t parent, const std::string &name, uint32_t type,
                  size_t size, Child &child, bool &found, std::string &error);
  bool findInode(uint32_t inode, Child &file, std::string &error);
  bool findDirectoryInode(uint32_t inode, Child &folder, std::string &error);
  bool fillFile(const Child &child, const std::string &path, HfsEntry &entry,
                std::string &error);
  bool fillCompression(const uint8_t *record, HfsEntry &entry,
                       std::string &error);
  bool visitDirectory(uint32_t directory, const std::string &prefix,
                      HfsVisitor &visitor, size_t depth, bool linked,
                      bool &stop, std::string &error);

  const archive::Source *disk;
  ForkReader reader;
  uint32_t blockSize;
  uint32_t totalBlocks;
  bool hfsx;
  BTree catalog;
  BTree extentsTree;
  BTree attributesTree;
  bool attributes;
  uint32_t privateDirectory; // of the inodes of hard-linked files
  uint32_t directoryInodes;  // of hard-linked directories
  // The entries below hard links of directories in this walk.
  uint64_t linkedEntries;
  uint64_t maxLinkedEntries;
  std::set<uint32_t> visited;
};

HfsVolume::HfsVolume() : impl(new Impl) {}

HfsVolume::~HfsVolume() { delete impl; }

bool HfsVolume::open(const archive::Source &partition, std::string &error) {
  delete impl;
  impl = new Impl;
  impl->disk = &partition;
  uint8_t header[512];

  if (partition.size() < 1024 + sizeof(header)) {
    error = "not an HFS+ volume";
    return false;
  }

  uint64_t base = 0;

  if (!partition.read(1024, header, sizeof(header), error))
    return false;

  // An HFS wrapper: the HFS+ volume is embedded in the allocation blocks of
  // an HFS volume.
  if (header[0] == 'B' && header[1] == 'D') {
    const uint32_t wrapperBlock = util::readBE32(header + 20);
    const uint64_t firstBlock = util::readBE16(header + 28);

    if (header[124] != 'H' || (header[125] != '+' && header[125] != 'X') ||
        wrapperBlock == 0) {
      error = "not an HFS+ volume (plain HFS)";
      return false;
    }

    base = firstBlock * 512 +
           static_cast<uint64_t>(util::readBE16(header + 126)) * wrapperBlock;

    if (base > partition.size() ||
        partition.size() - base < 1024 + sizeof(header) ||
        !partition.read(base + 1024, header, sizeof(header), error))
      return false;
  }

  if (header[0] != 'H' || (header[1] != '+' && header[1] != 'X')) {
    error = "not an HFS+ volume";
    return false;
  }

  impl->hfsx = header[1] == 'X';
  caseSensitive = impl->hfsx;
  impl->blockSize = util::readBE32(header + 40);
  impl->totalBlocks = util::readBE32(header + 44);

  if (impl->blockSize < 512 || impl->blockSize > (1u << 30) ||
      (impl->blockSize & (impl->blockSize - 1)) != 0 ||
      impl->totalBlocks == 0) {
    error = "invalid HFS+ volume header";
    return false;
  }

  allocationSize = impl->blockSize;
  impl->reader.disk = &partition;
  impl->reader.base = base;
  impl->reader.blockSize = impl->blockSize;

  const Fork extentsFork = parseFork(header + 192);
  const Fork catalogFork = parseFork(header + 272);
  const Fork attributesFork = parseFork(header + 352);

  // The extents overflow file has no overflow of its own.
  std::vector<HfsExtent> extentsList;

  for (int i = 0; i < 8; i++) {
    if (extentsFork.extents[i].count != 0)
      extentsList.push_back(extentsFork.extents[i]);
  }

  if (extentsFork.logicalSize != 0 &&
      !impl->extentsTree.open(impl->reader, extentsList,
                              extentsFork.logicalSize, error))
    return false;

  std::vector<HfsExtent> catalogList;

  if (!impl->completeExtents(catalogFork, CatalogFileId, 0, catalogList,
                             error) ||
      !impl->catalog.open(impl->reader, catalogList, catalogFork.logicalSize,
                          error))
    return false;

  if (attributesFork.logicalSize != 0) {
    std::vector<HfsExtent> attributesList;

    if (!impl->completeExtents(attributesFork, AttributesFileId, 0,
                               attributesList, error) ||
        !impl->attributesTree.open(impl->reader, attributesList,
                                   attributesFork.logicalSize, error))
      return false;

    impl->attributes = true;
  }

  // The root folder is the only child of the parent 1: its name is the name
  // of the volume.
  std::vector<Child> top;

  if (!impl->listChildren(RootParentId, top, error))
    return false;

  if (top.empty() || top[0].type != TypeFolder || top[0].record.size() < 88 ||
      util::readBE32(top[0].record.data() + 8) != RootFolderId) {
    error = "the HFS+ volume has no root folder";
    return false;
  }

  name = toUtf8(top[0].name);

  // The directories of the inodes of hard links are children of the root.
  std::vector<Child> rootChildren;

  if (!impl->listChildren(RootFolderId, rootChildren, error))
    return false;

  const std::vector<uint16_t> inodes = inodeDirectoryName();

  const std::vector<uint16_t> directories = directoryInodeDirectoryName();

  for (const Child &child : rootChildren) {
    if (child.type != TypeFolder || child.record.size() < 88)
      continue;

    if (child.name == inodes)
      impl->privateDirectory = util::readBE32(child.record.data() + 8);
    else if (child.name == directories)
      impl->directoryInodes = util::readBE32(child.record.data() + 8);
  }

  return true;
}

// The extents of a fork: the ones in its record and those of the extents
// overflow file.
bool HfsVolume::Impl::completeExtents(const Fork &fork, uint32_t fileId,
                                      uint8_t forkType,
                                      std::vector<HfsExtent> &out,
                                      std::string &error) {
  out.clear();
  uint64_t blocks = 0;

  for (int i = 0; i < 8; i++) {
    if (fork.extents[i].count == 0)
      break;

    out.push_back(fork.extents[i]);
    blocks += fork.extents[i].count;
  }

  while (blocks < fork.totalBlocks) {
    ExtentsSearch search;
    search.fileId = fileId;
    search.forkType = forkType;
    search.startBlock = static_cast<uint32_t>(blocks);
    bool found = false;
    std::string inner;
    const uint64_t before = blocks;

    if (!extentsTree.scan(
            search,
            [&](const uint8_t *key, size_t keyLength, const uint8_t *data,
                size_t dataLength) {
              if (search(key, keyLength) != 0 || dataLength < 64)
                return false;

              found = true;

              for (int i = 0; i < 8; i++) {
                const HfsExtent extent = {util::readBE32(data + 8 * i),
                                          util::readBE32(data + 8 * i + 4)};

                if (extent.count == 0)
                  break;

                out.push_back(extent);
                blocks += extent.count;
              }

              return false;
            },
            inner)) {
      error = inner;
      return false;
    }

    if (!found || blocks == before) {
      error = "a fork has extents that are not in the extents overflow file";
      return false;
    }

    if (out.size() > MaxEntryExtents) {
      error = "a fork has too many extents";
      return false;
    }
  }

  return true;
}

bool HfsVolume::Impl::listChildren(uint32_t parent,
                                   std::vector<Child> &children,
                                   std::string &error) {
  children.clear();
  CatalogSearch search;
  search.parent = parent;
  search.binary = hfsx;
  return catalog.scan(
      search,
      [&](const uint8_t *key, size_t keyLength, const uint8_t *data,
          size_t dataLength) {
        if (keyLength < 6 || util::readBE32(key) != parent)
          return false;

        const size_t units = util::readBE16(key + 4);

        if (dataLength < 2 || 6 + units * 2 > keyLength)
          return false;

        const uint32_t type = util::readBE16(data);

        if (type != TypeFolder && type != TypeFile)
          return true;

        Child child;
        child.type = type;

        for (size_t i = 0; i < units; i++)
          child.name.push_back(util::readBE16(key + 6 + 2 * i));

        child.record.assign(data, data + dataLength);
        children.push_back(child);
        return true;
      },
      error);
}

// The record of the given type and at least 'size' bytes with the name in
// the directory 'parent'.
bool HfsVolume::Impl::findRecord(uint32_t parent, const std::string &name,
                                 uint32_t type, size_t size, Child &child,
                                 bool &found, std::string &error) {
  CatalogSearch search;
  search.parent = parent;
  search.binary = hfsx;
  search.name = ascii16(name.c_str());
  found = false;

  return catalog.scan(
      search,
      [&](const uint8_t *key, size_t keyLength, const uint8_t *data,
          size_t dataLength) {
        if (search(key, keyLength) == 0 && dataLength >= size &&
            util::readBE16(data) == type) {
          child.type = type;
          child.record.assign(data, data + dataLength);
          found = true;
        }

        return false;
      },
      error);
}

// The record of the file "iNode<number>" in the directory of the inodes.
bool HfsVolume::Impl::findInode(uint32_t inode, Child &file,
                                std::string &error) {
  if (privateDirectory == 0) {
    error = "a hard link, but the volume has no directory for the inodes";
    return false;
  }

  bool found = false;

  if (!findRecord(privateDirectory, "iNode" + std::to_string(inode), TypeFile,
                  248, file, found, error))
    return false;

  if (!found) {
    error = "the inode of a hard link is missing";
    return false;
  }

  return true;
}

// The record of the folder "dir_<number>" of a hard-linked directory.
bool HfsVolume::Impl::findDirectoryInode(uint32_t inode, Child &folder,
                                         std::string &error) {
  bool found = false;

  if (directoryInodes != 0 &&
      !findRecord(directoryInodes, "dir_" + std::to_string(inode), TypeFolder,
                  88, folder, found, error))
    return false;

  if (!found) {
    error = "the directory of a directory hard link is missing";
    return false;
  }

  return true;
}

// The decmpfs attribute of a compressed file.
bool HfsVolume::Impl::fillCompression(const uint8_t *record, HfsEntry &entry,
                                      std::string &error) {
  const uint32_t fileId = util::readBE32(record + 8);
  std::vector<uint8_t> value;
  bool found = false;
  const std::vector<uint16_t> wanted = ascii16("com.apple.decmpfs");

  if (attributes) {
    AttributeSearch search;
    search.fileId = fileId;

    if (!attributesTree.scan(
            search,
            [&](const uint8_t *key, size_t keyLength, const uint8_t *data,
                size_t dataLength) {
              if (keyLength < 12 || util::readBE32(key + 2) != fileId)
                return false;

              const size_t units = util::readBE16(key + 10);

              if (12 + units * 2 > keyLength || units != wanted.size())
                return true;

              for (size_t i = 0; i < units; i++) {
                if (util::readBE16(key + 12 + 2 * i) != wanted[i])
                  return true;
              }

              // Inline data: type, 8 reserved bytes, size and the bytes.
              if (dataLength >= 16 && util::readBE32(data) == 0x10) {
                const size_t size = util::readBE32(data + 12);

                if (size <= dataLength - 16 && size <= MaxInlineSize) {
                  value.assign(data + 16, data + 16 + size);
                  found = true;
                }
              }

              return false;
            },
            error))
      return false;
  }

  if (!found || value.size() < 16 || memcmp(value.data(), "fpmc", 4) != 0) {
    entry.storage = HfsEntry::UNSUPPORTED;
    entry.compression = 0;
    return true;
  }

  entry.compression = util::readLE32(value.data() + 4);
  entry.size = util::readLE64(value.data() + 8);

  if (entry.compression == 3 || entry.compression == 7 ||
      entry.compression == 11) {
    if (entry.size > MaxInlineContent) {
      error = "implausible size of a file with its data in an attribute";
      return false;
    }

    entry.storage = HfsEntry::COMPRESSED_ATTR;
    entry.inlineData.assign(value.begin() + 16, value.end());
  } else if (entry.compression == 4 || entry.compression == 8 ||
             entry.compression == 12) {
    entry.storage = HfsEntry::COMPRESSED_RSRC;
    const Fork rsrc = parseFork(record + 168);
    entry.rsrcSize = rsrc.logicalSize;
    return completeExtents(rsrc, fileId, 0xff, entry.rsrcExtents, error);
  } else {
    entry.storage = HfsEntry::UNSUPPORTED;
  }

  return true;
}

// Fills an entry from a catalog record of a file (or of the inode of a hard
// link).
bool HfsVolume::Impl::fillFile(const Child &child, const std::string &path,
                               HfsEntry &entry, std::string &error) {
  const uint8_t *record = child.record.data();

  if (child.record.size() < 248) {
    error = "invalid catalog file record";
    return false;
  }

  Child inode;
  const bool link = memcmp(record + 48, "hlnk", 4) == 0 &&
                    memcmp(record + 52, "hfs+", 4) == 0;

  if (link) {
    entry.linkInode = util::readBE32(record + 44);

    if (!findInode(entry.linkInode, inode, error))
      return false;

    record = inode.record.data();
  }

  entry.path = path;
  entry.fileId = util::readBE32(record + 8);
  entry.uid = util::readBE32(record + 32);
  entry.gid = util::readBE32(record + 36);
  const uint32_t fileMode = util::readBE16(record + 42);
  const uint32_t ownerFlags = record[41];
  const uint32_t modified = util::readBE32(record + 16);
  entry.mtime = modified == 0 ? 0 : static_cast<int64_t>(modified) -
                                        HfsEpochOffset;
  entry.hasPermissions = fileMode != 0;

  switch (fileMode & 0170000) {
  case 0120000:
    entry.type = HfsEntry::SYMLINK;
    break;
  case 0100000:
  case 0:
    entry.type = HfsEntry::FILE;
    break;
  default:
    entry.type = HfsEntry::OTHER;
    break;
  }

  entry.mode = entry.hasPermissions ? fileMode : (0100000 | 0644);
  const Fork data = parseFork(record + 88);
  entry.size = data.logicalSize;

  if (entry.type == HfsEntry::OTHER)
    return true;

  if ((ownerFlags & UfCompressed) && entry.type == HfsEntry::FILE)
    return fillCompression(record, entry, error);

  entry.storage = HfsEntry::PLAIN;
  entry.forkSize = data.logicalSize;
  return completeExtents(data, static_cast<uint32_t>(entry.fileId), 0,
                         entry.extents, error);
}

bool HfsVolume::Impl::visitDirectory(uint32_t directory,
                                     const std::string &prefix,
                                     HfsVisitor &visitor, size_t depth,
                                     bool linked, bool &stop,
                                     std::string &error) {
  if (depth > MaxDepth || !visited.insert(directory).second) {
    error = "the catalog has a directory that contains itself";

    if (!prefix.empty())
      error += ": '" + prefix + "'";

    return false;
  }

  std::vector<Child> children;

  if (!listChildren(directory, children, error))
    return false;

  const std::vector<uint16_t> inodes = inodeDirectoryName();
  const std::vector<uint16_t> directories = directoryInodeDirectoryName();

  for (const Child &child : children) {
    if (child.record.size() < 88) {
      error = "invalid catalog record";
      return false;
    }

    // The directories of the inodes of hard links are not part of the tree.
    if (directory == RootFolderId && child.type == TypeFolder &&
        (child.name == inodes || child.name == directories))
      continue;

    if (linked && ++linkedEntries > maxLinkedEntries) {
      error = "the directory hard links of the volume hold more than " +
              std::to_string(maxLinkedEntries) + " entries";
      return false;
    }

    const std::string path = prefix.empty()
                                 ? toUtf8(child.name)
                                 : prefix + "/" + toUtf8(child.name);
    HfsEntry entry;
    bool isDirectory = child.type == TypeFolder;
    bool directoryLink = false;

    if (isDirectory) {
      fillFolder(child.record.data(), path, entry);
    } else if (isDirectoryLink(child.record)) {
      const uint32_t inode = util::readBE32(child.record.data() + 44);
      Child folder;

      if (!findDirectoryInode(inode, folder, error)) {
        error = "'" + path + "': " + error;
        return false;
      }

      fillFolder(folder.record.data(), path, entry);
      entry.linkInode = inode;
      isDirectory = directoryLink = true;
    } else if (!fillFile(child, path, entry, error)) {
      return false;
    }

    const HfsVisitor::Action action = visitor.entry(entry);

    if (action == HfsVisitor::STOP) {
      stop = true;
      return true;
    }

    if (isDirectory && action != HfsVisitor::SKIP) {
      // A catalog node ID of HFS+ has 32 bits.
      if (!visitDirectory(static_cast<uint32_t>(entry.fileId), path, visitor,
                          depth + 1,
                          linked || directoryLink, stop, error))
        return false;

      if (stop)
        return true;
    }
  }

  visited.erase(directory);
  return true;
}

bool HfsVolume::walk(HfsVisitor &visitor, std::string &error,
                     uint64_t maxLinkedEntries) {
  impl->visited.clear();
  impl->linkedEntries = 0;
  impl->maxLinkedEntries = maxLinkedEntries;
  bool stop = false;
  return impl->visitDirectory(RootFolderId, "", visitor, 0, false, stop,
                              error);
}

bool HfsVolume::Impl::readFork(const HfsEntry &entry, uint64_t offset,
                               uint8_t *buffer, size_t size,
                               std::string &error) const {
  return reader.read(entry.extents, entry.forkSize, offset, buffer, size,
                     error);
}

namespace {

enum Algorithm { ZLIB, LZVN, LZFSE };

// The algorithm of a decmpfs type of the compressed kinds.
Algorithm algorithmOf(uint32_t type) {
  return type == 7 || type == 8 ? LZVN : type == 11 || type == 12 ? LZFSE
                                                                   : ZLIB;
}

// A block of a compressed file. zlib data is stored (after the first byte) if
// that byte has 0x0f in its low bits. LZVN data is stored after 0x06, which a
// stream cannot start with (it would be the end of the stream). LZFSE data is
// stored after 0xff, as macOS 26 writes it, or 0x06; a stream starts with
// "bvx".
bool decodeBlock(Algorithm algorithm, const uint8_t *in, size_t inSize,
                 uint8_t *out, size_t outSize, std::string &error) {
  if (inSize == 0) {
    error = "empty compressed block";
    return false;
  }

  if (algorithm == ZLIB && (in[0] & 0x0f) == 0x0f) {
    if (inSize - 1 != outSize) {
      error = "stored block of the wrong size";
      return false;
    }

    memcpy(out, in + 1, outSize);
    return true;
  }

  if (algorithm != ZLIB &&
      (in[0] == 0x06 || (algorithm == LZFSE && in[0] == 0xff))) {
    if (inSize - 1 != outSize) {
      error = "stored block of the wrong size";
      return false;
    }

    memcpy(out, in + 1, outSize);
    return true;
  }

  size_t produced = 0;

  if (algorithm == LZVN) {
    if (!compress::decodeLzvn(in, inSize, out, outSize, produced, error))
      return false;

    if (produced != outSize) {
      error = "compressed block of the wrong size";
      return false;
    }

    return true;
  }

  if (algorithm == LZFSE) {
    // One byte of room tells a stream that is too long from one that fits.
    std::vector<uint8_t> room(outSize + 1);

    if (!compress::decodeLzfse(in, inSize, room.data(), room.size(), produced,
                               error))
      return false;

    if (produced != outSize) {
      error = "compressed block of the wrong size";
      return false;
    }

    memcpy(out, room.data(), outSize);
    return true;
  }

  const compress::ZlibResult result =
      compress::decodeZlib(in, inSize, out, outSize, produced, error);

  if (result == compress::ZLIB_TOO_LARGE || (result == compress::ZLIB_OK &&
                                             produced != outSize)) {
    error = "compressed block of the wrong size";
    return false;
  }

  return result == compress::ZLIB_OK;
}

} // unnamed namespace

// The data of a file whose blocks are in the resource fork (decmpfs types 4,
// 8 and 12). The blocks decode to 64 KiB each but the last. For type 4 the
// fork is a resource fork: a header whose first word is the offset of the
// block table, which has the number of blocks (little endian) and the offset
// (from the table) and size of each block. For types 8 and 12 it is only a
// table of the offsets of the blocks (little endian, from the start of the
// fork) with one more offset than there are blocks, so that the size of a
// block is the difference of two offsets.
bool HfsVolume::Impl::readCompressedFork(const HfsEntry &entry,
                                         uint64_t offset, uint8_t *buffer,
                                         size_t size,
                                         std::string &error) const {
  const Algorithm algorithm = algorithmOf(entry.compression);
  const uint64_t expected =
      entry.size / CompressedBlockSize +
      (entry.size % CompressedBlockSize != 0);
  const uint64_t first = offset / CompressedBlockSize;
  const uint64_t last = (offset + size - 1) / CompressedBlockSize;
  // Where the offset and the size of block 'b' are.
  std::vector<uint64_t> starts, lengths;

  if (algorithm == ZLIB) {
    uint8_t head[16];

    if (!reader.read(entry.rsrcExtents, entry.rsrcSize, 0, head, 16, error))
      return false;

    const uint64_t tableAt = static_cast<uint64_t>(util::readBE32(head)) + 4;
    uint8_t countBytes[4];

    if (!reader.read(entry.rsrcExtents, entry.rsrcSize, tableAt, countBytes,
                     4, error))
      return false;

    if (util::readLE32(countBytes) != expected) {
      error = "the block table of a compressed file does not match its size";
      return false;
    }

    std::vector<uint8_t> table(static_cast<size_t>(last - first + 1) * 8);

    if (!reader.read(entry.rsrcExtents, entry.rsrcSize,
                     tableAt + 4 + first * 8, table.data(), table.size(),
                     error))
      return false;

    for (uint64_t b = first; b <= last; b++) {
      const uint8_t *row = table.data() + (b - first) * 8;
      starts.push_back(tableAt + util::readLE32(row));
      lengths.push_back(util::readLE32(row + 4));
    }
  } else {
    uint8_t firstOffset[4];

    if (!reader.read(entry.rsrcExtents, entry.rsrcSize, 0, firstOffset, 4,
                     error))
      return false;

    // The first offset is the size of the table.
    const uint64_t tableSize = (expected + 1) * 4;

    if (tableSize > UINT32_MAX || tableSize > entry.rsrcSize ||
        util::readLE32(firstOffset) != tableSize) {
      error = "the block table of a compressed file does not match its size";
      return false;
    }

    std::vector<uint8_t> table(static_cast<size_t>(last - first + 2) * 4);

    if (!reader.read(entry.rsrcExtents, entry.rsrcSize, first * 4,
                     table.data(), table.size(), error))
      return false;

    for (uint64_t b = first; b <= last; b++) {
      const uint64_t from = util::readLE32(table.data() + (b - first) * 4);
      const uint64_t to = util::readLE32(table.data() + (b - first + 1) * 4);

      if (from < tableSize || to <= from || to > entry.rsrcSize) {
        error = "invalid compressed block";
        return false;
      }

      starts.push_back(from);
      lengths.push_back(to - from);
    }
  }

  std::vector<uint8_t> packed, plain;

  for (uint64_t b = first; b <= last; b++) {
    const uint64_t at = starts[static_cast<size_t>(b - first)];
    const uint64_t packedSize = lengths[static_cast<size_t>(b - first)];
    const uint64_t blockStart = b * CompressedBlockSize;
    const size_t plainSize = static_cast<size_t>(std::min<uint64_t>(
        CompressedBlockSize, entry.size - blockStart));

    if (packedSize > CompressedBlockSize * 2u) {
      error = "invalid compressed block";
      return false;
    }

    packed.resize(static_cast<size_t>(packedSize));
    plain.resize(plainSize);

    if (!reader.read(entry.rsrcExtents, entry.rsrcSize, at, packed.data(),
                     packed.size(), error) ||
        !decodeBlock(algorithm, packed.data(), packed.size(), plain.data(),
                     plain.size(), error))
      return false;

    const uint64_t from = std::max<uint64_t>(offset, blockStart);
    const uint64_t to =
        std::min<uint64_t>(offset + size, blockStart + plainSize);
    memcpy(buffer + (from - offset), plain.data() + (from - blockStart),
           static_cast<size_t>(to - from));
  }

  return true;
}

bool HfsVolume::readFile(const HfsEntry &entry, uint64_t offset,
                         uint8_t *buffer, size_t size,
                         std::string &error) const {
  if (offset > entry.size || size > entry.size - offset) {
    error = "read beyond the end of a file";
    return false;
  }

  if (size == 0)
    return true;

  switch (entry.storage) {
  case HfsEntry::PLAIN:
    return impl->readFork(entry, offset, buffer, size, error);

  case HfsEntry::COMPRESSED_ATTR: {
    std::vector<uint8_t> whole(static_cast<size_t>(entry.size));

    if (!decodeBlock(algorithmOf(entry.compression), entry.inlineData.data(),
                     entry.inlineData.size(), whole.data(), whole.size(),
                     error))
      return false;

    memcpy(buffer, whole.data() + offset, size);
    return true;
  }

  case HfsEntry::COMPRESSED_RSRC:
    return impl->readCompressedFork(entry, offset, buffer, size, error);

  default:
    break;
  }

  error = entry.compression == 0
              ? "a compressed file without its decmpfs attribute"
              : "unsupported HFS compression type " +
                    std::to_string(entry.compression);
  return false;
}

bool HfsVolume::readResourceFork(const HfsEntry &entry, uint64_t offset,
                                 uint8_t *buffer, size_t size,
                                 std::string &error) const {
  return impl->reader.read(entry.rsrcExtents, entry.rsrcSize, offset, buffer,
                           size, error);
}

bool HfsVolume::readLink(const HfsEntry &entry, std::string &target,
                         std::string &error) const {
  if (entry.type != HfsEntry::SYMLINK || entry.size > MaxLinkSize) {
    error = "not a symbolic link";
    return false;
  }

  std::vector<uint8_t> bytes(static_cast<size_t>(entry.size));

  if (!readFile(entry, 0, bytes.data(), bytes.size(), error))
    return false;

  target.assign(bytes.begin(), bytes.end());
  return true;
}

bool HfsFileSource::read(uint64_t offset, uint8_t *buffer, size_t size,
                         std::string &error) const {
  if (offset > entry.size || size > entry.size - offset) {
    error = "a read beyond the end of " + entry.path;
    return false;
  }

  return size == 0 || volume.readFile(entry, offset, buffer, size, error);
}

} // namespace image
