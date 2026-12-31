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

#include "common/formats/image/apfs/volume-writer.h"

#include <algorithm>
#include <map>

#include "common/base/util/bytes.h"
#include "common/base/util/civil-time.h"
#include "common/formats/image/apfs/btree-writer.h"
#include "common/formats/image/apfs/geometry.h"
#include "common/formats/image/apfs/names.h"
#include "common/formats/image/apfs/records.h"
#include "common/formats/image/metadata-limit.h"

namespace image {
namespace apfs {

namespace {

typedef std::vector<uint8_t> Bytes;

// The parent of the root folder and of private-dir.
const uint64_t RootParentId = 1;
const uint64_t PrivateFolderId = 3;

const char *const FinderInfoName = "com.apple.FinderInfo";
const char *const ResourceForkName = "com.apple.ResourceFork";
const char *const SymlinkName = "com.apple.fs.symlink";

// Flags of attribute records.
const uint16_t AttributeStream = 0x0001;
const uint16_t AttributeEmbedded = 0x0002;
const uint16_t AttributeSystemOwned = 0x0004;
// Of an attribute whose stream is not a resource fork.
const uint16_t AttributeOtherStream = 0x0010;

// internal_flags of an inode.
const uint64_t InodeHasFinderInfo = 0x0100;
const uint64_t InodeHasResourceFork = 0x4000;
const uint64_t InodeNoResourceFork = 0x8000;

// Extended fields.
const uint8_t InodeNameField = 4;
const uint8_t InodeStreamField = 8;
const uint8_t EntrySiblingField = 1;
const uint8_t FieldDoNotCopy = 0x02;
const uint8_t FieldSystem = 0x20;

// Of the keys and values of physical extents in the extent reference tree.
const uint64_t ExtentKind = 2;
const uint64_t NewExtentKind = 1;
const unsigned KindShift = 60;

const uint32_t VolumeSuperblockMagic = 0x42535041; // "APSB"
const uint64_t HardLinkMapRecords = 0x02;          // a feature
const uint64_t CaseInsensitive = 0x01;             // incompatible features
const uint64_t NormalizationInsensitive = 0x08;
const uint64_t Unencrypted = 0x01; // of apfs_fs_flags
// apfs_meta_crypto of a volume without encryption, as newfs_apfs writes it.
const uint32_t MetaCrypto[] = {5, 0, 6, 0x1a43005b, 1};
const size_t VolumeNameSize = 256;

// The bytes that a record takes in memory besides its key and value.
const uint64_t RecordOverhead = 128;
// What a map or set takes for one element besides the element.
const uint64_t NodeOverhead = 32;
// The metadata limit counts bytes of names and values that are kept twice: the
// caller keeps them as long as the writer keeps its copy. The records and the
// nodes, which are further copies, are counted on their own.
const uint64_t InputCopies = 2;

uint64_t blocksOf(uint64_t size) {
  return size / WriterBlockSize + (size % WriterBlockSize != 0);
}

void appendLE16(Bytes &out, uint16_t value) {
  out.resize(out.size() + 2);
  util::writeLE16(&out[out.size() - 2], value);
}

void appendLE32(Bytes &out, uint32_t value) {
  out.resize(out.size() + 4);
  util::writeLE32(&out[out.size() - 4], value);
}

void appendLE64(Bytes &out, uint64_t value) {
  out.resize(out.size() + 8);
  util::writeLE64(&out[out.size() - 8], value);
}

// A name with its NUL.
void appendName(Bytes &out, const std::string &name) {
  out.insert(out.end(), name.begin(), name.end());
  out.push_back(0);
}

// Nanoseconds since 1970 as APFS stores them.
uint64_t toTime(int64_t seconds, uint32_t nanoseconds = 0) {
  return static_cast<uint64_t>(util::getNanosecondTime(seconds, nanoseconds));
}

struct Field {
  uint8_t type;
  uint8_t flags;
  Bytes data;
};

// The extended fields of an inode or directory entry: their number and the
// size of their data, the descriptions and the data, each padded to 8 bytes.
void appendFields(Bytes &out, const std::vector<Field> &fields) {
  size_t used = 0;

  for (const Field &field : fields)
    used += (field.data.size() + 7) / 8 * 8;

  appendLE16(out, static_cast<uint16_t>(fields.size()));
  appendLE16(out, static_cast<uint16_t>(used));

  for (const Field &field : fields) {
    out.push_back(field.type);
    out.push_back(field.flags);
    appendLE16(out, static_cast<uint16_t>(field.data.size()));
  }

  for (const Field &field : fields) {
    out.insert(out.end(), field.data.begin(), field.data.end());
    out.resize(out.size() + (8 - field.data.size() % 8) % 8);
  }
}

// The description of a data stream: its size, the size of its blocks, no
// encryption, what was written to it and read from it.
void appendStream(Bytes &out, uint64_t size, uint64_t written) {
  appendLE64(out, size);
  appendLE64(out, blocksOf(size) * WriterBlockSize);
  appendLE64(out, 0);
  appendLE64(out, written);
  appendLE64(out, 0);
}

// An attribute of an object. Small values are read by prepare(), 'source' has
// the others.
struct Attribute {
  std::string name;
  uint64_t stream; // the identifier of the data stream, or 0
  uint64_t size;
  Bytes value;
  std::shared_ptr<const archive::Source> source;
};

// A file, folder or symbolic link: what has an inode.
struct Object {
  Object() : entry(0), id(0), dataSize(0), links(1), children(0) {}

  size_t entry;
  uint64_t id;
  uint64_t dataSize;
  uint32_t links;    // the names of a file
  uint32_t children; // of a folder
  std::vector<Attribute> attributes; // in the order of their names
  std::vector<size_t> names; // the entries of a file with several names
};

struct Stream {
  uint64_t id; // that of the object or of the attribute
  uint64_t size;
  std::shared_ptr<const archive::Source> source;
};

// A record of a tree with what orders it: the object and type, then the hash
// of the name of a directory entry or the identifier of a sibling, then the
// bytes of the name. macOS does not compare the length of the name that the
// key of a directory entry has with the hash. The records of the extent
// reference tree are ordered by the block, which is in 'id'.
struct Record {
  uint64_t id;
  uint8_t type;
  uint64_t number;
  std::string name;
  Bytes key;
  Bytes value;

  bool operator<(const Record &other) const {
    if (id != other.id)
      return id < other.id;

    if (type != other.type)
      return type < other.type;

    if (number != other.number)
      return number < other.number;

    return name < other.name;
  }
};

// The records of the file-system tree and of the extent reference tree.
class Records {
public:
  explicit Records(uint64_t limit)
      : left(limit), limit(limit), limited(false) {}

  // The memory that the records take.
  uint64_t bytes() const { return limit - left; }

  void add(uint64_t id, RecordType type, const Bytes &keyRest, Bytes value,
           uint64_t number = 0, const std::string &name = std::string()) {
    Record record = {id, static_cast<uint8_t>(type), number, name, Bytes(),
                     std::move(value)};
    record.key.reserve(8 + keyRest.size());
    appendLE64(record.key, id | static_cast<uint64_t>(type) << KindShift);
    record.key.insert(record.key.end(), keyRest.begin(), keyRest.end());
    append(records, std::move(record));
  }

  // The extent of 'blocks' blocks from 'block', which belongs to 'owner'.
  void addExtent(uint64_t block, uint64_t blocks, uint64_t owner) {
    Record record = {block, 0, 0, std::string(), Bytes(), Bytes()};
    appendLE64(record.key, block | ExtentKind << KindShift);
    appendLE64(record.value, blocks | NewExtentKind << KindShift);
    appendLE64(record.value, owner);
    appendLE32(record.value, 1); // references
    append(extents, std::move(record));
  }

  // Whether records were left out for the limit.
  bool isOverLimit() const { return limited; }

  std::vector<Record> records;
  std::vector<Record> extents;

private:
  void append(std::vector<Record> &list, Record record) {
    const uint64_t size = record.key.size() + record.value.size() +
                          record.name.size() + RecordOverhead;

    if (limited || size > left) {
      limited = true;
      return;
    }

    left -= size;
    list.push_back(std::move(record));
  }

  uint64_t left;
  uint64_t limit;
  bool limited;
};

// The memory that an entry takes besides its attributes, with what the writer
// makes for it: an object and two numbers.
uint64_t getEntryBytes(const VolumeInputEntry &entry) {
  return sizeof(VolumeInputEntry) + sizeof(Object) +
         sizeof(size_t) + sizeof(uint64_t) +
         InputCopies * (entry.name.size() + entry.target.size() +
                        entry.finderInfo.size());
}

// Adds the sorted records, which are released as they go.
bool fillTree(std::vector<Record> &records, BTreeWriter &tree,
              std::string &error) {
  std::sort(records.begin(), records.end());

  for (Record &record : records) {
    if (!tree.add(std::move(record.key), std::move(record.value), error))
      return false;
  }

  records.clear();
  tree.pack();
  return true;
}

std::vector<uint64_t> numbersFrom(uint64_t first, size_t count) {
  std::vector<uint64_t> numbers(count);

  for (size_t i = 0; i < count; ++i)
    numbers[i] = first + i;

  return numbers;
}

// Makes the nodes of a tree with the identifiers 'ids' and puts them into the
// blocks from 'first'.
void placeTree(const BTreeWriter &tree, const std::vector<uint64_t> &ids,
               uint64_t first, std::vector<Block> &blocks) {
  std::vector<std::vector<uint8_t> > nodes;
  tree.build(ids, nodes);

  for (size_t i = 0; i < nodes.size(); ++i)
    blocks.push_back(Block{first + i, std::move(nodes[i])});
}

// The tree of an object map: the objects 'ids', which are in order, are in the
// blocks from 'firstBlock'.
BTreeWriter makeMapTree(const std::vector<uint64_t> &ids,
                        uint64_t firstBlock) {
  BTreeWriter tree(getObjectMapKind());
  std::string error;

  for (size_t i = 0; i < ids.size(); ++i) {
    Bytes key;
    appendLE64(key, ids[i]);
    appendLE64(key, WriterTransaction);
    Bytes value;
    appendLE32(value, 0); // flags
    appendLE32(value, WriterBlockSize);
    appendLE64(value, firstBlock + i);
    // The sizes are those of the tree, so that this cannot fail.
    tree.add(std::move(key), std::move(value), error);
  }

  tree.pack();
  return tree;
}

Block makeObjectMap(uint64_t block, uint64_t tree, uint32_t flags) {
  Bytes object(WriterBlockSize);
  const uint32_t treeType = StoragePhysical | OBJECT_BTREE;
  util::writeLE32(&object[32], flags);
  util::writeLE32(&object[40], treeType);
  util::writeLE32(&object[44], treeType); // of the tree of snapshots
  util::writeLE64(&object[48], tree);
  finishObject(object.data(), object.size(), block,
               StoragePhysical | OBJECT_MAP, 0);
  return Block{block, std::move(object)};
}

} // unnamed namespace

struct VolumeWriter::Impl {
  Impl()
      : entries(nullptr), settings(nullptr), files(0), folders(0), symlinks(0),
        nextInodeId(FirstUserInode), memory(0), recordBytes(0),
        dataBlocks(0), fsNodes(0), extentNodes(0), mapNodes(0) {}

  std::string getPath(size_t entry) const;
  bool checkEntries(std::string &error);
  // Counts bytes before they are allocated.
  bool count(uint64_t bytes, std::string &error);
  bool checkNames(std::string &error) const;
  bool checkAttributes(size_t entry, std::string &error) const;
  bool addObjects(std::string &error);
  bool addAttributes(Object &object, std::string &error);
  bool addStreams(std::string &error);
  void addEntryRecord(Records &records, uint64_t parent,
                      const std::string &name, uint64_t id, FileType type,
                      uint64_t sibling) const;
  void addInodeRecord(Records &records, uint64_t id, uint64_t parent,
                      const std::string &name, uint32_t mode, uint32_t uid,
                      uint32_t gid, uint64_t modified, uint32_t count,
                      uint64_t flags, uint64_t dataSize) const;
  void addObjectRecords(Records &records, const Object &object) const;
  // Fills and packs the trees, with the data from 'dataBlock' on.
  bool makeTrees(uint64_t dataBlock, BTreeWriter &fsTree,
                 BTreeWriter &extentTree, std::string &error);
  Block makeSuperblock(uint64_t block, uint64_t mapBlock, uint64_t extentTree,
                       uint64_t snapshotTree, uint64_t allocated) const;

  const std::vector<VolumeInputEntry> *entries;
  const VolumeSettings *settings;
  std::vector<Object> objects;    // the root first
  std::vector<size_t> objectOf;   // of each entry
  std::vector<uint64_t> siblings; // of each entry, 0 without one
  std::vector<Stream> streams;    // in the order of their blocks
  uint64_t files;
  uint64_t folders;
  uint64_t symlinks;
  uint64_t nextInodeId;
  // What the metadata limit counts, together with the records and the nodes of
  // the trees: the entries with their attributes.
  uint64_t memory;
  uint64_t recordBytes;
  uint64_t dataBlocks;
  size_t fsNodes;
  size_t extentNodes;
  size_t mapNodes;
};

std::string VolumeWriter::Impl::getPath(size_t entry) const {
  std::string path;

  while (entry != 0) {
    path = path.empty() ? (*entries)[entry].name
                        : (*entries)[entry].name + "/" + path;
    entry = (*entries)[entry].parent;
  }

  return path.empty() ? "/" : path;
}

bool VolumeWriter::Impl::count(uint64_t bytes, std::string &error) {
  if (bytes > settings->metadataLimit - memory)
    return checkMetadataLimit(UINT64_MAX, settings->metadataLimit, error);

  memory += bytes;
  return true;
}

bool VolumeWriter::Impl::checkEntries(std::string &error) {
  const std::vector<VolumeInputEntry> &list = *entries;

  if (list.empty() || list[0].type != VOLUME_FOLDER) {
    error = "the root of the volume is not a folder";
    return false;
  }

  std::string reason;

  if (!checkVolumeName(list[0].name, reason)) {
    error = "the name of the volume: " + reason;
    return false;
  }

  for (size_t i = 0; i < list.size(); ++i) {
    const VolumeInputEntry &entry = list[i];

    if (!count(getEntryBytes(entry), error))
      return false;

    for (const VolumeInputAttribute &attribute : entry.attributes) {
      if (!count(sizeof(VolumeInputAttribute) +
                     InputCopies * attribute.name.size(),
                 error))
        return false;
    }

    if (i > 0) {
      if (entry.parent >= i || list[entry.parent].type != VOLUME_FOLDER) {
        error = "an entry is not below a folder";
        return false;
      }

      if (!checkName(entry.name, reason)) {
        error = getPath(i) + ": " + reason;
        return false;
      }
    }

    if (entry.hardLinkOf != NotLinked) {
      if (entry.type != VOLUME_FILE || entry.hardLinkOf >= i ||
          list[entry.hardLinkOf].type != VOLUME_FILE ||
          list[entry.hardLinkOf].hardLinkOf != NotLinked) {
        error = "a hard link does not name a file before it";
        return false;
      }

      continue;
    }

    if (!entry.finderInfo.empty() && entry.finderInfo.size() != 32) {
      error = getPath(i) + ": the Finder info does not have 32 bytes";
      return false;
    }

    if (entry.type == VOLUME_SYMLINK) {
      if (entry.target.empty() ||
          entry.target.find('\0') != std::string::npos) {
        error = getPath(i) + ": the target of the symbolic link is empty or "
                             "has a NUL";
        return false;
      }

      if (entry.target.size() > MaxSymlinkTargetBytes) {
        error = getPath(i) + ": the target of the symbolic link is longer "
                             "than 1023 bytes";
        return false;
      }
    }

    if (!checkAttributes(i, error))
      return false;
  }

  return checkNames(error);
}

// No folder has two names that APFS takes for the same one.
bool VolumeWriter::Impl::checkNames(std::string &error) const {
  const std::vector<VolumeInputEntry> &list = *entries;
  std::map<std::pair<size_t, std::u32string>, size_t> names;
  // Of the map, which is gone when the function ends.
  uint64_t bytes = 0;

  for (size_t i = 1; i < list.size(); ++i) {
    std::u32string key = getNameKey(list[i].name, settings->caseSensitive);
    bytes += NodeOverhead + sizeof(*names.begin()) +
             key.size() * sizeof(char32_t);

    if (bytes > settings->metadataLimit - memory)
      return checkMetadataLimit(UINT64_MAX, settings->metadataLimit, error);

    const auto inserted = names.insert(std::make_pair(
        std::make_pair(list[i].parent, std::move(key)), i));

    if (!inserted.second) {
      error = getPath(inserted.first->second) + " and " + getPath(i) +
              ": the two names are the same on this volume";
      return false;
    }
  }

  return true;
}

bool VolumeWriter::Impl::checkAttributes(size_t index,
                                         std::string &error) const {
  const VolumeInputEntry &entry = (*entries)[index];
  std::vector<std::string> names;

  for (const VolumeInputAttribute &attribute : entry.attributes) {
    std::string reason;

    if (!checkAttributeName(attribute.name, reason)) {
      error = getPath(index) + ": " + attribute.name + ": " + reason;
      return false;
    }

    // These have places of their own in an entry.
    if (attribute.name == FinderInfoName ||
        attribute.name == ResourceForkName || attribute.name == SymlinkName) {
      error = getPath(index) + ": " + attribute.name +
              ": not allowed as an attribute";
      return false;
    }

    names.push_back(attribute.name);
  }

  std::sort(names.begin(), names.end());

  if (std::adjacent_find(names.begin(), names.end()) != names.end()) {
    error = getPath(index) + ": two attributes with one name";
    return false;
  }

  return true;
}

// The attributes of an object as they are written, without the identifiers of
// their streams.
bool VolumeWriter::Impl::addAttributes(Object &object, std::string &error) {
  const VolumeInputEntry &entry = (*entries)[object.entry];
  const size_t expected = entry.attributes.size() +
                          !entry.finderInfo.empty() +
                          (entry.resourceFork != nullptr) +
                          (entry.type == VOLUME_SYMLINK);

  // Their names and values are counted below, before they are read.
  if (!count(expected * sizeof(Attribute), error))
    return false;

  const auto add = [&object](
                       const std::string &name,
                       const std::shared_ptr<const archive::Source> &source,
                       Bytes value) {
    const uint64_t size = source ? source->size() : value.size();
    object.attributes.push_back(
        Attribute{name, 0, size, std::move(value), source});
  };

  for (const VolumeInputAttribute &attribute : entry.attributes)
    add(attribute.name, attribute.value, Bytes());

  if (!entry.finderInfo.empty())
    add(FinderInfoName, nullptr, entry.finderInfo);

  if (entry.type == VOLUME_FILE && entry.resourceFork &&
      entry.resourceFork->size() != 0)
    add(ResourceForkName, entry.resourceFork, Bytes());

  if (entry.type == VOLUME_SYMLINK) {
    Bytes target;
    appendName(target, entry.target);
    add(SymlinkName, nullptr, std::move(target));
  }

  std::sort(object.attributes.begin(), object.attributes.end(),
            [](const Attribute &a, const Attribute &b) {
              return a.name < b.name;
            });

  for (Attribute &attribute : object.attributes) {
    // A resource fork is a data stream whatever its size.
    const bool read = attribute.source && attribute.name != ResourceForkName &&
                      attribute.size <= MaxEmbeddedAttributeBytes;
    const uint64_t kept = read ? attribute.size : attribute.value.size();

    if (!count(attribute.name.size() + InputCopies * kept, error))
      return false;

    if (!read)
      continue;

    attribute.value.resize(static_cast<size_t>(attribute.size));
    std::string reason;

    if (!attribute.value.empty() &&
        !attribute.source->read(0, attribute.value.data(),
                                attribute.value.size(), reason)) {
      error = getPath(object.entry) + ": " + reason;
      return false;
    }

    attribute.source.reset();
  }

  return true;
}

// The identifiers of the objects, in the order of the entries.
bool VolumeWriter::Impl::addObjects(std::string &error) {
  const std::vector<VolumeInputEntry> &list = *entries;
  objectOf.assign(list.size(), 0);
  siblings.assign(list.size(), 0);

  for (size_t i = 0; i < list.size(); ++i) {
    if (i > 0)
      ++objects[objectOf[list[i].parent]].children;

    if (list[i].hardLinkOf != NotLinked) {
      objectOf[i] = objectOf[list[i].hardLinkOf];
      Object &object = objects[objectOf[i]];

      if (object.names.empty())
        object.names.push_back(object.entry);

      object.names.push_back(i);
      ++object.links;
      continue;
    }

    Object object;
    object.entry = i;
    object.id = i == 0 ? RootInode : nextInodeId++;

    if (list[i].type == VOLUME_FILE && list[i].data)
      object.dataSize = list[i].data->size();

    if (i > 0) {
      files += list[i].type == VOLUME_FILE;
      folders += list[i].type == VOLUME_FOLDER;
      symlinks += list[i].type == VOLUME_SYMLINK;
    }

    if (!addAttributes(object, error))
      return false;

    objectOf[i] = objects.size();
    objects.push_back(std::move(object));
  }

  return true;
}

// The identifiers of the streams of attributes, then those of the siblings,
// and the list of everything that has data.
bool VolumeWriter::Impl::addStreams(std::string &error) {
  const auto add = [this, &error](
                       uint64_t id, uint64_t size,
                       const std::shared_ptr<const archive::Source> &source,
                       size_t entry) {
    // Sizes above that of the largest container would overflow the sums.
    if (size > MaxContainerBlocks * WriterBlockSize ||
        dataBlocks + blocksOf(size) > MaxContainerBlocks) {
      error = getPath(entry) + ": the data does not fit into a container";
      return false;
    }

    dataBlocks += blocksOf(size);
    streams.push_back(Stream{id, size, source});
    return true;
  };

  for (Object &object : objects) {
    if (object.dataSize != 0 &&
        !add(object.id, object.dataSize, (*entries)[object.entry].data,
             object.entry))
      return false;

    for (Attribute &attribute : object.attributes) {
      if (!attribute.source)
        continue;

      attribute.stream = nextInodeId++;

      if (!add(attribute.stream, attribute.size, attribute.source,
               object.entry))
        return false;
    }
  }

  for (const Object &object : objects) {
    for (size_t entry : object.names)
      siblings[entry] = nextInodeId++;
  }

  return true;
}

void VolumeWriter::Impl::addEntryRecord(Records &records, uint64_t parent,
                                        const std::string &name, uint64_t id,
                                        FileType type,
                                        uint64_t sibling) const {
  const uint32_t hash = getNameHash(name, settings->caseSensitive);
  Bytes key;
  appendLE32(key, hash << 10 | static_cast<uint32_t>(name.size() + 1));
  appendName(key, name);
  Bytes value;
  appendLE64(value, id);
  appendLE64(value, toTime(settings->time)); // added
  appendLE16(value, static_cast<uint16_t>(type));

  if (sibling != 0) {
    Field field = {EntrySiblingField, FieldDoNotCopy, Bytes()};
    appendLE64(field.data, sibling);
    appendFields(value, {field});
  }

  records.add(parent, RECORD_DIR_ENTRY, key, std::move(value), hash, name);
}

void VolumeWriter::Impl::addInodeRecord(
    Records &records, uint64_t id, uint64_t parent, const std::string &name,
    uint32_t mode, uint32_t uid, uint32_t gid, uint64_t modified,
    uint32_t count, uint64_t flags, uint64_t dataSize) const {
  Bytes value;
  appendLE64(value, parent);
  appendLE64(value, id);       // the identifier of the data stream
  appendLE64(value, modified); // created
  appendLE64(value, modified);
  appendLE64(value, toTime(settings->time)); // changed
  appendLE64(value, modified);               // accessed
  appendLE64(value, flags);
  appendLE32(value, count); // children or names
  appendLE32(value, 0);     // protection class
  appendLE32(value, 1);     // generation
  appendLE32(value, 0);     // BSD flags
  appendLE32(value, uid);
  appendLE32(value, gid);
  appendLE16(value, static_cast<uint16_t>(mode));
  appendLE16(value, 0);
  appendLE64(value, 0); // size of the uncompressed file

  std::vector<Field> fields(1, Field{InodeNameField, FieldDoNotCopy, Bytes()});
  appendName(fields[0].data, name);

  if (dataSize != 0) {
    Field stream = {InodeStreamField, FieldSystem, Bytes()};
    appendStream(stream.data, dataSize, dataSize);
    fields.push_back(std::move(stream));
  }

  appendFields(value, fields);
  records.add(id, RECORD_INODE, Bytes(), std::move(value));
}

// The records of an object, without its data and the entries of a folder.
void VolumeWriter::Impl::addObjectRecords(Records &records,
                                          const Object &object) const {
  const VolumeInputEntry &entry = (*entries)[object.entry];
  const bool root = object.entry == 0;
  // macOS makes all symbolic links 0755.
  const uint32_t mode =
      entry.type == VOLUME_FOLDER    ? 0040000 | (entry.mode & 07777)
      : entry.type == VOLUME_SYMLINK ? 0120755
                                     : 0100000 | (entry.mode & 07777);
  uint64_t flags = InodeNoResourceFork;

  for (const Attribute &attribute : object.attributes) {
    if (attribute.name == ResourceForkName)
      flags = (flags & ~InodeNoResourceFork) | InodeHasResourceFork;
    else if (attribute.name == FinderInfoName)
      flags |= InodeHasFinderInfo;
  }

  addInodeRecord(
      records, object.id,
      root ? RootParentId : objects[objectOf[entry.parent]].id,
      root ? "root" : entry.name, mode, entry.uid, entry.gid,
      toTime(entry.modificationTime, entry.modificationNanoseconds),
      entry.type == VOLUME_FOLDER ? object.children : object.links, flags,
      object.dataSize);

  if (object.dataSize != 0) {
    Bytes references;
    appendLE32(references, 1);
    records.add(object.id, RECORD_DSTREAM_ID, Bytes(), std::move(references));
  }

  for (const Attribute &attribute : object.attributes) {
    Bytes key;
    appendLE16(key, static_cast<uint16_t>(attribute.name.size() + 1));
    appendName(key, attribute.name);
    uint16_t attributeFlags = AttributeEmbedded;
    Bytes data = attribute.value;

    if (attribute.name == SymlinkName)
      attributeFlags |= AttributeSystemOwned;

    if (attribute.stream != 0) {
      // Only a resource fork counts as written.
      const bool resourceFork = attribute.name == ResourceForkName;
      attributeFlags = resourceFork ? AttributeStream
                                    : AttributeStream | AttributeOtherStream;
      data.clear();
      appendLE64(data, attribute.stream);
      appendStream(data, attribute.size, resourceFork ? attribute.size : 0);
    }

    Bytes value;
    appendLE16(value, attributeFlags);
    appendLE16(value, static_cast<uint16_t>(data.size()));
    value.insert(value.end(), data.begin(), data.end());
    records.add(object.id, RECORD_XATTR, key, std::move(value), 0,
                attribute.name);
  }

  for (size_t name : object.names) {
    const VolumeInputEntry &link = (*entries)[name];
    const uint64_t sibling = siblings[name];
    Bytes key;
    appendLE64(key, sibling);
    Bytes value;
    appendLE64(value, objects[objectOf[link.parent]].id);
    appendLE16(value, static_cast<uint16_t>(link.name.size() + 1));
    appendName(value, link.name);
    records.add(object.id, RECORD_SIBLING_LINK, key, std::move(value),
                sibling);
    Bytes file;
    appendLE64(file, object.id);
    records.add(sibling, RECORD_SIBLING_MAP, Bytes(), std::move(file));
  }
}

bool VolumeWriter::Impl::makeTrees(uint64_t dataBlock, BTreeWriter &fsTree,
                                   BTreeWriter &extentTree,
                                   std::string &error) {
  // count() keeps 'memory' within the limit.
  Records records(settings->metadataLimit - memory);
  addEntryRecord(records, RootParentId, "root", RootInode, TYPE_DIRECTORY, 0);
  addEntryRecord(records, RootParentId, "private-dir", PrivateFolderId,
                 TYPE_DIRECTORY, 0);
  addInodeRecord(records, PrivateFolderId, RootParentId, "private-dir",
                 0040644, 0, 0, toTime(settings->time), 0, InodeNoResourceFork,
                 0);

  for (size_t i = 1; i < entries->size() && !records.isOverLimit(); ++i) {
    const VolumeInputEntry &entry = (*entries)[i];
    const FileType type = entry.type == VOLUME_FOLDER    ? TYPE_DIRECTORY
                          : entry.type == VOLUME_SYMLINK ? TYPE_SYMLINK
                                                         : TYPE_REGULAR;
    addEntryRecord(records, objects[objectOf[entry.parent]].id, entry.name,
                   objects[objectOf[i]].id, type, siblings[i]);
  }

  for (size_t i = 0; i < objects.size() && !records.isOverLimit(); ++i)
    addObjectRecords(records, objects[i]);

  uint64_t block = dataBlock;

  for (const Stream &stream : streams) {
    const uint64_t blocks = blocksOf(stream.size);
    Bytes key;
    appendLE64(key, 0); // the offset in the stream
    Bytes value;
    appendLE64(value, blocks * WriterBlockSize);
    appendLE64(value, block);
    appendLE64(value, 0); // encryption
    records.add(stream.id, RECORD_FILE_EXTENT, key, std::move(value));
    records.addExtent(block, blocks, stream.id);
    block += blocks;
  }

  // Records stops counting at the limit, so there is no real number.
  if (records.isOverLimit())
    return checkMetadataLimit(UINT64_MAX, settings->metadataLimit, error);

  recordBytes = records.bytes();
  return fillTree(records.records, fsTree, error) &&
         fillTree(records.extents, extentTree, error);
}

Block VolumeWriter::Impl::makeSuperblock(uint64_t block, uint64_t mapBlock,
                                         uint64_t extentTree,
                                         uint64_t snapshotTree,
                                         uint64_t allocated) const {
  Bytes object(WriterBlockSize);
  uint8_t *data = object.data();
  const uint64_t now = toTime(settings->time);
  util::writeLE32(data + 32, VolumeSuperblockMagic);
  util::writeLE64(data + 40, HardLinkMapRecords);
  util::writeLE64(data + 56, settings->caseSensitive
                                 ? NormalizationInsensitive
                                 : CaseInsensitive);
  util::writeLE64(data + 88, allocated);

  for (size_t i = 0; i < sizeof(MetaCrypto) / sizeof(MetaCrypto[0]); ++i)
    util::writeLE32(data + 96 + 4 * i, MetaCrypto[i]);

  util::writeLE32(data + 116, StorageVirtual | OBJECT_BTREE);
  util::writeLE32(data + 120, StoragePhysical | OBJECT_BTREE);
  util::writeLE32(data + 124, StoragePhysical | OBJECT_BTREE);
  util::writeLE64(data + 128, mapBlock);
  util::writeLE64(data + 136, FsTreeRootId);
  util::writeLE64(data + 144, extentTree);
  util::writeLE64(data + 152, snapshotTree);
  util::writeLE64(data + 176, nextInodeId);
  util::writeLE64(data + 184, files);
  util::writeLE64(data + 192, folders);
  util::writeLE64(data + 200, symlinks);
  util::writeLE64(data + 224, dataBlocks); // allocated ever
  std::copy(settings->uuid, settings->uuid + 16, data + 240);
  util::writeLE64(data + 256, now); // modified
  util::writeLE64(data + 264, Unencrypted);

  // Who made the volume, when and in which transaction.
  static const char Creator[] = "hdiutil";
  std::copy(Creator, Creator + sizeof(Creator), data + 272);
  util::writeLE64(data + 304, now);
  util::writeLE64(data + 312, WriterTransaction);

  static_assert(MaxVolumeNameBytes < VolumeNameSize, "no room for the NUL");
  const std::string &name = (*entries)[0].name;
  const std::string volumeName = name.empty() ? "untitled" : name;
  std::copy(volumeName.begin(), volumeName.end(), data + 704);
  util::writeLE32(data + 960, 3); // the next document identifier
  // The types of trees that the volume does not have, and fields that the
  // reference does not describe, with the values that newfs_apfs writes.
  util::writeLE32(data + 1040, StoragePhysical | OBJECT_BTREE);
  util::writeLE32(data + 1044, StoragePhysical | OBJECT_BTREE);
  util::writeLE64(data + 1056, WriterTransaction);
  util::writeLE32(data + 1064, 0x10);
  util::writeLE32(data + 1068, static_cast<uint32_t>(WriterTransaction));
  util::writeLE64(data + 1104, WriterTransaction);
  util::writeLE64(data + 1120, WriterTransaction);
  util::writeLE64(data + 1128, 0xc);
  finishObject(data, object.size(), VolumeSuperblockId,
               StorageVirtual | OBJECT_VOLUME, 0);
  return Block{block, std::move(object)};
}

VolumeWriter::VolumeWriter() {}

VolumeWriter::~VolumeWriter() {}

bool VolumeWriter::prepare(const std::vector<VolumeInputEntry> &entries,
                           const VolumeSettings &settings,
                           std::string &error) {
  impl.reset(new Impl);
  impl->entries = &entries;
  impl->settings = &settings;
  impl->memory = 0;

  if (!impl->checkEntries(error) || !impl->addObjects(error) ||
      !impl->addStreams(error))
    return false;

  // The node counts do not depend on the places of the data.
  BTreeWriter fsTree(getFsTreeKind());
  BTreeWriter extentTree(getExtentReferenceTreeKind());

  if (!impl->makeTrees(0, fsTree, extentTree, error))
    return false;

  impl->fsNodes = fsTree.nodeCount();
  impl->extentNodes = extentTree.nodeCount();
  impl->mapNodes =
      makeMapTree(std::vector<uint64_t>(impl->fsNodes), 0).nodeCount();

  // The nodes that build() makes are in memory besides the records.
  return checkMetadataLimit(impl->memory + impl->recordBytes +
                                getMetadataBlocks() * WriterBlockSize,
                            settings.metadataLimit, error);
}

uint64_t VolumeWriter::getMetadataBlocks() const {
  // The object map of the volume with its tree, the extent reference tree,
  // the snapshot metadata tree, the file-system tree, the volume superblock
  // and the object map of the container with its tree.
  return 1 + impl->mapNodes + impl->extentNodes + 1 + impl->fsNodes + 1 + 2;
}

uint64_t VolumeWriter::getDataBlocks() const { return impl->dataBlocks; }

bool VolumeWriter::build(uint64_t firstBlock, VolumeBlocks &volume,
                         std::string &error) {
  volume = VolumeBlocks();
  uint64_t next = firstBlock;
  const auto take = [&next](size_t count) {
    const uint64_t first = next;
    next += count;
    return first;
  };
  const uint64_t mapBlock = take(1);
  const uint64_t mapTreeBlock = take(impl->mapNodes);
  const uint64_t extentBlock = take(impl->extentNodes);
  const uint64_t snapshotBlock = take(1);
  const uint64_t fsBlock = take(impl->fsNodes);
  const uint64_t superblock = take(1);
  const uint64_t containerMapBlock = take(1);
  const uint64_t containerTreeBlock = take(1);
  const uint64_t dataStart = next;

  BTreeWriter fsTree(getFsTreeKind());
  BTreeWriter extentTree(getExtentReferenceTreeKind());

  if (!impl->makeTrees(dataStart, fsTree, extentTree, error))
    return false;

  if (fsTree.nodeCount() != impl->fsNodes ||
      extentTree.nodeCount() != impl->extentNodes) {
    error = "the sizes of the trees changed";
    return false;
  }

  // The nodes of the file-system tree are virtual objects, those of the other
  // trees have their blocks as identifiers.
  ObjectIds objectIds;
  std::vector<uint64_t> fsIds(impl->fsNodes, FsTreeRootId);

  for (size_t i = 1; i < fsIds.size(); ++i)
    fsIds[i] = objectIds.take();

  std::vector<Block> &blocks = volume.blocks;
  blocks.push_back(makeObjectMap(mapBlock, mapTreeBlock, 0));
  placeTree(makeMapTree(fsIds, fsBlock),
            numbersFrom(mapTreeBlock, impl->mapNodes), mapTreeBlock, blocks);
  placeTree(extentTree, numbersFrom(extentBlock, impl->extentNodes),
            extentBlock, blocks);
  BTreeWriter snapshotTree(getSnapshotMetadataTreeKind());
  snapshotTree.pack();
  placeTree(snapshotTree, {snapshotBlock}, snapshotBlock, blocks);
  placeTree(fsTree, fsIds, fsBlock, blocks);
  // Everything of the volume but its superblock.
  blocks.push_back(impl->makeSuperblock(
      superblock, mapBlock, extentBlock, snapshotBlock,
      superblock - firstBlock + impl->dataBlocks));
  // om_flags 1: the object map of a container has no snapshots.
  blocks.push_back(makeObjectMap(containerMapBlock, containerTreeBlock, 1));
  placeTree(makeMapTree({VolumeSuperblockId}, superblock),
            {containerTreeBlock}, containerTreeBlock, blocks);

  uint64_t block = dataStart;

  for (const Stream &stream : impl->streams) {
    volume.data.push_back(DataExtent{block, stream.size, stream.source});
    block += blocksOf(stream.size);
  }

  volume.objectMapBlock = containerMapBlock;
  volume.nextObjectId = objectIds.next();
  return true;
}

} // namespace apfs
} // namespace image
