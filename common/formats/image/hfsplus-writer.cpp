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

#include "common/formats/image/hfsplus-writer.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"
#include "common/formats/image/hfs-btree-writer.h"
#include "common/formats/image/hfs-format.h"
#include "common/formats/image/hfs-names.h"

namespace image {

namespace {

const uint32_t BlockSize = 4096;
const uint32_t SectorBytes = 512;
const uint32_t ForkClumpSize = 65536;
const uint32_t VolumeAttributes = 0x80000100; // unmounted, unused node fix
const size_t HeaderSize = 512;

// Flags of catalog records.
const uint16_t ThreadExists = 0x0002;
const uint16_t HasAttributes = 0x0004;
const uint16_t HasFolderCount = 0x0010;
const uint16_t HasLinkChain = 0x0020;
// Of the permissions.
const uint8_t UserImmutable = 0x02;
// Of the Finder info.
const uint16_t FinderHasBeenInited = 0x0100;
// Invisible and name locked, of the private folders.
const uint16_t FinderInvisibleLocked = 0x5000;

const uint32_t InlineAttributeRecord = 0x10;
const uint32_t ForkAttributeRecord = 0x20;

typedef std::vector<uint8_t> Bytes;

uint32_t hfsDate(int64_t seconds) {
  // 0 means that there is no date, so the first second after 1904 is the
  // earliest one.
  if (seconds < 1 - HfsEpochOffset)
    return 1;

  if (seconds > UINT32_MAX - HfsEpochOffset)
    return UINT32_MAX;

  return static_cast<uint32_t>(seconds + HfsEpochOffset);
}

uint64_t blocksOf(uint64_t size) {
  return size / BlockSize + (size % BlockSize != 0);
}

void appendName(Bytes &out, const std::u16string &name) {
  util::appendBE16(out, static_cast<uint16_t>(name.size()));

  for (char16_t unit : name)
    util::appendBE16(out, unit);
}

// The bytes of a symbolic link's target.
class TargetSource : public archive::Source {
public:
  explicit TargetSource(const std::string &target) : target(target) {}

  uint64_t size() const override { return target.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &) const override {
    memcpy(buffer, target.data() + offset, size);
    return true;
  }

private:
  std::string target;
};

// The allocation file: the blocks up to 'used' and the last one are in use.
class BitmapSource : public archive::Source {
public:
  BitmapSource() : used(0), total(0), length(0) {}

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &) const override {
    for (size_t i = 0; i < size; ++i) {
      const uint64_t first = (offset + i) * 8;
      uint8_t byte = 0;

      for (unsigned bit = 0; bit < 8; ++bit) {
        const uint64_t block = first + bit;

        if (block < used || block == total - 1)
          byte |= static_cast<uint8_t>(0x80 >> bit);
      }

      buffer[i] = byte;
    }

    return true;
  }

  uint64_t used;
  uint64_t total;
  uint64_t length;
};

// A fork whose extent is written into a record of a tree once the blocks are
// assigned.
struct Fork {
  const archive::Source *source;
  uint64_t size;
  uint32_t start;
  size_t record;
  size_t offset; // of the fork data in the data of the record
};

void appendForkData(Bytes &out, uint64_t size, uint64_t blocks,
                    uint32_t clumpSize) {
  util::appendBE64(out, size);
  util::appendBE32(out, clumpSize);
  util::appendBE32(out, static_cast<uint32_t>(blocks));
  util::appendBE32(out, 0); // the start block, filled in later
  util::appendBE32(out, static_cast<uint32_t>(blocks));
  out.resize(out.size() + 7 * 8);
}

void setForkStart(uint8_t *forkData, uint32_t start) {
  util::writeBE32(forkData + 16, start);
}

// A part of the volume that is not zero.
struct Segment {
  uint64_t offset;
  uint64_t length;
  const uint8_t *bytes; // or null, then 'source' has them
  const archive::Source *source;
};

enum ItemKind {
  FOLDER_ITEM,
  FILE_ITEM, // also a symbolic link
  INODE_ITEM,
  LINK_ITEM,
  PRIVATE_FOLDER_ITEM,
  FOLDER_THREAD_ITEM,
  FILE_THREAD_ITEM
};

// A record of the catalog that is to be written: the key, and what the data
// is made from. A thread record has the parent and name of its folder or file
// instead of an entry.
struct Item {
  uint32_t parent; // of the key
  uint32_t name;   // index into the names; 0 is the empty name of a thread
  uint32_t id;
  uint32_t entry;
  uint32_t threadParent;
  uint32_t threadName;
  uint8_t kind;
};

struct Name {
  std::u16string units;
  std::u16string key;
};

struct Attribute {
  uint32_t file;
  std::u16string name;
  size_t entry;
  size_t index; // in the attributes of the entry
};

// The dates of a record: created, content and attributes modified, accessed
// and backed up (never).
void appendDates(Bytes &data, uint32_t created, uint32_t modified,
                 uint32_t changed) {
  util::appendBE32(data, created);
  util::appendBE32(data, modified);
  util::appendBE32(data, changed);
  util::appendBE32(data, modified);
  util::appendBE32(data, 0);
}

void appendPermissions(Bytes &data, uint32_t uid, uint32_t gid,
                       uint8_t ownerFlags, uint16_t mode, uint32_t special) {
  util::appendBE32(data, uid);
  util::appendBE32(data, gid);
  data.push_back(0); // admin flags
  data.push_back(ownerFlags);
  util::appendBE16(data, mode);
  util::appendBE32(data, special);
}

// The user info and the extended Finder info of a record.
void appendFinderInfo(Bytes &data, const Bytes &info) {
  const size_t start = data.size();
  data.insert(data.end(), info.begin(), info.end());
  data.resize(start + 32);
}

// The Finder info of the private folders of hard links.
Bytes privateFinderInfo() {
  Bytes info(32, 0);
  util::writeBE16(&info[8], FinderInvisibleLocked);
  return info;
}

} // unnamed namespace

struct HfsPlusWriter::Impl {
  Impl()
      : input(nullptr), entries(0),
        extents(BlockSize, 10, HfsTreeBigKeys, 0),
        catalog(BlockSize, 516, HfsTreeBigKeys | HfsTreeVariableIndexKeys,
                0xcf),
        attributes(2 * BlockSize, 266,
                   HfsTreeBigKeys | HfsTreeVariableIndexKeys, 0),
        time(0), totalBlocks(0), usedBlocks(0), deviceSize(0),
        nextId(HfsFirstUserId), fileCount(0), folderCount(0) {}

  bool build(const std::vector<HfsInputEntry> &list,
             const HfsVolumeOptions &options, std::string &error);

  std::string getPath(size_t entry) const;
  bool checkEntries(std::string &error) const;
  bool assignIds(std::string &error);
  bool addName(const std::string &name, size_t entry, std::string &error);
  bool listItems(std::string &error);
  bool buildCatalog(const HfsVolumeOptions &options, std::string &error);
  bool addRecord(const Item &item, std::string &error);
  void makeFolder(const Item &item, Bytes &data) const;
  bool makeFile(const Item &item, Bytes &data, std::string &error);
  void makeThread(const Item &item, Bytes &data) const;
  void addFork(const archive::Source *source, size_t offset, Bytes &data);
  void addItems(uint32_t parent, uint32_t name, uint32_t id, size_t entry,
                ItemKind kind);
  const std::vector<HfsInputEntry> &list() const { return *input; }
  bool buildAttributes(const HfsVolumeOptions &options, std::string &error);
  bool allocate(const HfsVolumeOptions &options, std::string &error);
  void buildHeader(const HfsVolumeOptions &options);
  void addSegment(uint64_t block, const archive::Source &source);
  bool checkLimit(const HfsVolumeOptions &options, std::string &error) const;

  const std::vector<HfsInputEntry> *input;
  size_t entries;
  std::vector<uint32_t> ids;      // of the record of each entry
  std::vector<uint32_t> inodeIds; // of the inode of the first entry of a file
  std::vector<uint32_t> links;    // the number of names of such an entry
  std::vector<uint32_t> previousLink;
  std::vector<uint32_t> nextLink;
  std::vector<uint32_t> valence;
  std::vector<bool> attributed; // the entry has attributes
  std::vector<uint32_t> nameOfEntry;
  std::vector<Name> names;
  std::vector<Item> items;
  uint32_t inodeFolder = 0;
  uint32_t directoryInodeFolder = 0;

  HfsBTreeWriter extents;
  HfsBTreeWriter catalog;
  HfsBTreeWriter attributes;
  std::vector<Fork> forks;          // of the files, in the order of the catalog
  std::vector<Fork> attributeForks; // of large attributes
  std::vector<std::unique_ptr<TargetSource> > targets;

  int64_t time;
  uint64_t totalBlocks;
  uint64_t usedBlocks; // without the last block
  uint64_t bitmapBlocks = 0;
  uint64_t deviceSize;
  uint32_t nextId;
  uint32_t fileCount;
  uint32_t folderCount;

  BitmapSource bitmap;
  Bytes header;      // block 0
  Bytes alternate;   // the copy of the volume header
  std::vector<Segment> segments;
  std::vector<ByteRange> free;
};

std::string HfsPlusWriter::Impl::getPath(size_t entry) const {
  std::string path;

  while (entry != 0) {
    path = path.empty() ? (*input)[entry].name
                        : (*input)[entry].name + "/" + path;
    entry = (*input)[entry].parent;
  }

  return path.empty() ? "/" : path;
}

bool HfsPlusWriter::Impl::checkEntries(std::string &error) const {
  const std::vector<HfsInputEntry> &list = *input;

  if (list.empty() || list[0].type != HFS_FOLDER) {
    error = "the root of the volume is not a folder";
    return false;
  }

  if (list.size() > MaxHfsEntries) {
    error = "more than 10000000 entries";
    return false;
  }

  for (size_t i = 0; i < list.size(); ++i) {
    const HfsInputEntry &entry = list[i];

    if (i > 0 && (entry.parent >= i ||
                  list[entry.parent].type != HFS_FOLDER)) {
      error = "an entry is not below a folder";
      return false;
    }

    if (entry.hardLinkOf != HfsNotLinked) {
      if (entry.type != HFS_FILE || entry.hardLinkOf >= i ||
          list[entry.hardLinkOf].type != HFS_FILE ||
          list[entry.hardLinkOf].hardLinkOf != HfsNotLinked) {
        error = "a hard link does not name a file before it";
        return false;
      }

      continue;
    }

    if (!entry.finderInfo.empty() && entry.finderInfo.size() != 32) {
      error = getPath(i) + ": the Finder info does not have 32 bytes";
      return false;
    }

    // The types and creators of hard links and symbolic links mark those.
    if (entry.type == HFS_FILE && !entry.finderInfo.empty() &&
        (memcmp(entry.finderInfo.data(), "hlnkhfs+", 8) == 0 ||
         memcmp(entry.finderInfo.data(), "slnkrhap", 8) == 0)) {
      error = getPath(i) + ": the Finder info has the type and creator of a "
                           "link";
      return false;
    }

    for (const HfsInputAttribute &attribute : entry.attributes) {
      if (!attribute.value) {
        error = getPath(i) + ": the attribute " + attribute.name +
                " has no value";
        return false;
      }
    }

    if (entry.type == HFS_SYMLINK && entry.target.empty()) {
      error = getPath(i) + ": the symbolic link has no target";
      return false;
    }
  }

  return true;
}

// Every entry has a record; a file with several names also has an inode in
// the private folder.
bool HfsPlusWriter::Impl::assignIds(std::string &) {
  const std::vector<HfsInputEntry> &list = *input;
  ids.assign(entries, 0);
  inodeIds.assign(entries, 0);
  links.assign(entries, 1);
  previousLink.assign(entries, 0);
  nextLink.assign(entries, 0);
  valence.assign(entries, 0);
  ids[0] = HfsRootFolderId;
  bool hasLinks = false;

  for (size_t i = 1; i < entries; ++i) {
    ids[i] = nextId++;
    ++valence[list[i].parent];

    if (list[i].hardLinkOf != HfsNotLinked) {
      ++links[list[i].hardLinkOf];
      hasLinks = true;
    }
  }

  if (!hasLinks)
    return true;

  inodeFolder = nextId++;
  directoryInodeFolder = nextId++;
  valence[0] += 2;
  std::vector<uint32_t> last(entries, 0);

  for (size_t i = 1; i < entries; ++i) {
    const size_t target =
        list[i].hardLinkOf != HfsNotLinked ? list[i].hardLinkOf : i;

    if (list[target].type != HFS_FILE || links[target] < 2)
      continue;

    if (target == i)
      inodeIds[i] = nextId++;

    previousLink[i] = last[target] ? ids[last[target]] : 0;

    if (last[target])
      nextLink[last[target]] = ids[i];

    last[target] = static_cast<uint32_t>(i);
  }

  return true;
}

// The name of the entry 'entry' as it is stored, which is added to the names.
bool HfsPlusWriter::Impl::addName(const std::string &name, size_t entry,
                                  std::string &error) {
  Name encoded;

  if (!encodeHfsName(name, encoded.units, error)) {
    error = getPath(entry) + ": " + error;
    return false;
  }

  encoded.key = foldHfsName(encoded.units);
  nameOfEntry.push_back(static_cast<uint32_t>(names.size()));
  names.push_back(std::move(encoded));
  return true;
}

// A record of a folder or file and the thread record that finds it by its
// ID.
void HfsPlusWriter::Impl::addItems(uint32_t parent, uint32_t name,
                                   uint32_t id, size_t entry, ItemKind kind) {
  const Item item = {parent, name, id, static_cast<uint32_t>(entry), 0, 0,
                     static_cast<uint8_t>(kind)};
  items.push_back(item);
  const Item thread = {
      id, 0, id, static_cast<uint32_t>(entry), parent, name,
      static_cast<uint8_t>(kind == FOLDER_ITEM || kind == PRIVATE_FOLDER_ITEM
                               ? FOLDER_THREAD_ITEM
                               : FILE_THREAD_ITEM)};
  items.push_back(thread);
}

bool HfsPlusWriter::Impl::listItems(std::string &error) {
  const std::vector<HfsInputEntry> &list = *input;
  names.assign(1, Name());
  nameOfEntry.clear();

  for (size_t i = 0; i < entries; ++i) {
    if (!addName(list[i].name, i, error))
      return false;
  }

  addItems(HfsRootParentId, nameOfEntry[0], HfsRootFolderId, 0, FOLDER_ITEM);
  std::u16string reserved[2];
  reserved[0] = foldHfsName(std::u16string(
      HfsInodeFolderName,
      sizeof(HfsInodeFolderName) / sizeof(char16_t) - 1));
  reserved[1] = foldHfsName(HfsDirectoryInodeFolderName);

  for (size_t i = 1; i < entries; ++i) {
    const uint32_t parent = ids[list[i].parent];
    const std::u16string &key = names[nameOfEntry[i]].key;

    if (parent == HfsRootFolderId &&
        (key == reserved[0] || key == reserved[1])) {
      error = getPath(i) + ": the name is reserved for hard links";
      return false;
    }

    const bool linked = list[i].hardLinkOf != HfsNotLinked || inodeIds[i] != 0;
    addItems(parent, nameOfEntry[i], ids[i], i,
            linked ? LINK_ITEM
                   : list[i].type == HFS_FOLDER ? FOLDER_ITEM : FILE_ITEM);
  }

  if (inodeFolder == 0)
    return true;

  // The private folders and the inodes in the first of them.
  const uint32_t folderIds[2] = {inodeFolder, directoryInodeFolder};

  for (unsigned i = 0; i < 2; ++i) {
    Name name;
    name.units = i == 0 ? std::u16string(HfsInodeFolderName,
                                         sizeof(HfsInodeFolderName) /
                                                 sizeof(char16_t) -
                                             1)
                        : std::u16string(HfsDirectoryInodeFolderName);
    name.key = foldHfsName(name.units);
    names.push_back(name);
    addItems(HfsRootFolderId, static_cast<uint32_t>(names.size() - 1),
            folderIds[i], 0, PRIVATE_FOLDER_ITEM);
  }

  for (size_t i = 1; i < entries; ++i) {
    if (inodeIds[i] == 0)
      continue;

    Name name;

    for (char c : "iNode" + std::to_string(inodeIds[i]))
      name.units += static_cast<char16_t>(c);

    name.key = foldHfsName(name.units);
    names.push_back(name);
    addItems(inodeFolder, static_cast<uint32_t>(names.size() - 1), inodeIds[i],
            i, INODE_ITEM);
  }

  return true;
}

void HfsPlusWriter::Impl::makeThread(const Item &item, Bytes &data) const {
  util::appendBE16(data, item.kind == FOLDER_THREAD_ITEM
                             ? HfsFolderThreadRecord
                             : HfsFileThreadRecord);
  util::appendBE16(data, 0);
  util::appendBE32(data, item.threadParent);
  appendName(data, names[item.threadName].units);
}

void HfsPlusWriter::Impl::makeFolder(const Item &item, Bytes &data) const {
  const bool isPrivate = item.kind == PRIVATE_FOLDER_ITEM;
  const HfsInputEntry &entry = list()[item.entry];
  uint16_t flags = isPrivate ? HasFolderCount : 0;
  uint32_t count = valence[item.entry];

  if (isPrivate) {
    count = 0;

    for (size_t i = 0; i < entries; ++i)
      count += item.id == inodeFolder && inodeIds[i] != 0;
  } else if (attributed[item.entry]) {
    flags |= HasAttributes;
  }

  util::appendBE16(data, HfsFolderRecord);
  util::appendBE16(data, flags);
  util::appendBE32(data, count);
  util::appendBE32(data, item.id);

  if (isPrivate) {
    appendDates(data, hfsDate(time), hfsDate(time), hfsDate(time));
    appendPermissions(data, 0, 0, UserImmutable,
                      item.id == inodeFolder ? 040000 : 041555, 1);
    appendFinderInfo(data, privateFinderInfo());
  } else {
    const uint32_t modified = hfsDate(entry.modificationTime);
    appendDates(data, modified, modified, hfsDate(time));
    appendPermissions(data, entry.uid, entry.gid, 0,
                      static_cast<uint16_t>(040000 | (entry.mode & 07777)),
                      item.id == HfsRootFolderId ? 0 : 1);
    appendFinderInfo(data, entry.finderInfo);
  }

  util::appendBE32(data, 0); // text encoding
  util::appendBE32(data, 0);
}

// Appends the fork data of 'source' and remembers where its extent belongs.
void HfsPlusWriter::Impl::addFork(const archive::Source *source,
                                  size_t offset, Bytes &data) {
  const uint64_t size = source ? source->size() : 0;
  appendForkData(data, size, blocksOf(size), size ? ForkClumpSize : 0);

  if (size == 0)
    return;

  const Fork fork = {source, size, 0, catalog.getRecordCount(), offset};
  forks.push_back(fork);
}

bool HfsPlusWriter::Impl::makeFile(const Item &item, Bytes &data,
                                   std::string &) {
  const HfsInputEntry &entry = list()[item.entry];
  const bool isInode = item.kind == INODE_ITEM;
  const bool isLink = item.kind == LINK_ITEM;
  const size_t target =
      entry.hardLinkOf != HfsNotLinked ? entry.hardLinkOf : item.entry;
  const uint32_t modified =
      isLink ? hfsDate(time) : hfsDate(entry.modificationTime);
  uint16_t flags = ThreadExists;

  if (isLink || isInode)
    flags |= HasLinkChain;

  if (!isLink && attributed[item.entry])
    flags |= HasAttributes;

  util::appendBE16(data, HfsFileRecord);
  util::appendBE16(data, flags);
  // An inode names the first of its links.
  util::appendBE32(data, isInode ? ids[item.entry] : 0);
  util::appendBE32(data, item.id);
  appendDates(data, modified, modified, hfsDate(time));

  Bytes info(32, 0);
  const archive::Source *fork = nullptr;
  const archive::Source *resource = nullptr;

  if (isLink) {
    appendPermissions(data, previousLink[item.entry], nextLink[item.entry],
                      UserImmutable, 0100444, inodeIds[target]);
    memcpy(info.data(), "hlnkhfs+", 8);
    util::writeBE16(&info[8], FinderHasBeenInited);
  } else {
    if (!entry.finderInfo.empty())
      info = entry.finderInfo;

    uint16_t mode =
        static_cast<uint16_t>(0100000 | (entry.mode & 07777));

    if (entry.type == HFS_SYMLINK) {
      mode = 0120755;
      memcpy(info.data(), "slnkrhap", 8);
      targets.emplace_back(new TargetSource(entry.target));
      fork = targets.back().get();
    } else {
      fork = entry.data.get();
      resource = entry.resourceFork.get();
    }

    appendPermissions(data, entry.uid, entry.gid, 0, mode,
                      isInode ? links[item.entry] : 1);
  }

  appendFinderInfo(data, info);
  util::appendBE32(data, 0); // text encoding
  util::appendBE32(data, 0);
  addFork(fork, data.size(), data);
  addFork(resource, data.size(), data);
  return true;
}

// Adds the record of 'item' to the catalog.
bool HfsPlusWriter::Impl::addRecord(const Item &item, std::string &error) {
  Bytes key;
  util::appendBE32(key, item.parent);
  appendName(key, names[item.name].units);
  Bytes data;

  if (item.kind == FOLDER_ITEM || item.kind == PRIVATE_FOLDER_ITEM)
    makeFolder(item, data);
  else if (item.kind == FOLDER_THREAD_ITEM || item.kind == FILE_THREAD_ITEM)
    makeThread(item, data);
  else if (!makeFile(item, data, error))
    return false;

  if (!catalog.add(key, data, error)) {
    error = getPath(item.entry) + ": " + error;
    return false;
  }

  return true;
}

bool HfsPlusWriter::Impl::buildCatalog(const HfsVolumeOptions &options,
                                       std::string &error) {
  std::sort(items.begin(), items.end(), [this](const Item &a, const Item &b) {
    if (a.parent != b.parent)
      return a.parent < b.parent;

    return names[a.name].key < names[b.name].key;
  });

  for (size_t i = 0; i < items.size(); ++i) {
    if (i > 0 && items[i - 1].parent == items[i].parent &&
        names[items[i - 1].name].key == names[items[i].name].key) {
      error = getPath(items[i - 1].entry) + " and " + getPath(items[i].entry) +
              " have the same name for HFS+";
      return false;
    }

    if (!addRecord(items[i], error) || !checkLimit(options, error))
      return false;

    if (items[i].kind == FOLDER_ITEM && items[i].id != HfsRootFolderId)
      ++folderCount;
    else if (items[i].kind == PRIVATE_FOLDER_ITEM)
      ++folderCount;
    else if (items[i].kind == FILE_ITEM || items[i].kind == INODE_ITEM ||
             items[i].kind == LINK_ITEM)
      ++fileCount;
  }

  items.clear();
  items.shrink_to_fit();
  return catalog.finish(error);
}

// The attributes of the folders, files and inodes, in the order of their IDs
// and names.
bool HfsPlusWriter::Impl::buildAttributes(const HfsVolumeOptions &options,
                                          std::string &error) {
  std::vector<Attribute> all;

  for (size_t i = 0; i < entries; ++i) {
    const HfsInputEntry &entry = list()[i];

    if (entry.hardLinkOf != HfsNotLinked)
      continue;

    for (size_t a = 0; a < entry.attributes.size(); ++a) {
      Attribute attribute;
      attribute.file = inodeIds[i] ? inodeIds[i] : ids[i];
      attribute.entry = i;
      attribute.index = a;

      if (!encodeHfsAttributeName(entry.attributes[a].name, attribute.name,
                                  error)) {
        error = getPath(i) + ": " + error;
        return false;
      }

      all.push_back(std::move(attribute));
    }
  }

  std::sort(all.begin(), all.end(),
            [](const Attribute &a, const Attribute &b) {
              return a.file != b.file ? a.file < b.file : a.name < b.name;
            });

  for (size_t n = 0; n < all.size(); ++n) {
    const Attribute &attribute = all[n];
    const archive::Source &value =
        *list()[attribute.entry].attributes[attribute.index].value;

    if (n > 0 && all[n - 1].file == attribute.file &&
        all[n - 1].name == attribute.name) {
      error = getPath(attribute.entry) + ": two attributes have the same name";
      return false;
    }

    Bytes key;
    util::appendBE16(key, 0);
    util::appendBE32(key, attribute.file);
    util::appendBE32(key, 0); // the start block
    appendName(key, attribute.name);
    Bytes data;
    const uint64_t size = value.size();

    if (size <= MaxInlineAttributeSize) {
      util::appendBE32(data, InlineAttributeRecord);
      util::appendBE32(data, 0);
      util::appendBE32(data, 0);
      util::appendBE32(data, static_cast<uint32_t>(size));
      data.resize(data.size() + static_cast<size_t>(size));

      if (size > 0 &&
          !value.read(0, &data[data.size() - size], static_cast<size_t>(size),
                      error))
        return false;
    } else {
      util::appendBE32(data, ForkAttributeRecord);
      util::appendBE32(data, 0);
      const Fork fork = {&value, size, 0, attributes.getRecordCount(),
                         data.size()};
      attributeForks.push_back(fork);
      appendForkData(data, size, blocksOf(size), ForkClumpSize);
    }

    if (!attributes.add(key, data, error)) {
      error = getPath(attribute.entry) + ": " + error;
      return false;
    }

    if (!checkLimit(options, error))
      return false;
  }

  return attributes.finish(error);
}

void HfsPlusWriter::Impl::addSegment(uint64_t block,
                                     const archive::Source &source) {
  const Segment segment = {block * BlockSize, source.size(), nullptr, &source};
  segments.push_back(segment);
}

// Places the allocation file, the trees and the forks, in this order behind
// block 0, and leaves the last block for the alternate volume header.
bool HfsPlusWriter::Impl::allocate(const HfsVolumeOptions &options,
                                   std::string &error) {
  uint64_t content = 1 + blocksOf(extents.size()) +
                     blocksOf(catalog.size()) + blocksOf(attributes.size()) + 1;

  // The block numbers have 32 bits. Checking every fork keeps the sum from
  // wrapping around.
  for (const std::vector<Fork> *group : {&forks, &attributeForks}) {
    for (const Fork &fork : *group) {
      const uint64_t blocks = blocksOf(fork.size);

      if (content > UINT32_MAX || blocks > UINT32_MAX - content) {
        error = "the volume is too large";
        return false;
      }

      content += blocks;
    }
  }

  if (options.sectors == 0) {
    bitmapBlocks = 1;

    while (blocksOf((content + bitmapBlocks + 7) / 8) > bitmapBlocks)
      ++bitmapBlocks;

    totalBlocks = content + bitmapBlocks;
    deviceSize = totalBlocks * BlockSize;
  } else {
    if (options.sectors > (static_cast<uint64_t>(UINT32_MAX) + 1) * 8) {
      error = "the volume is too large";
      return false;
    }

    totalBlocks = options.sectors * SectorBytes / BlockSize;
    deviceSize = options.sectors * SectorBytes;
    bitmapBlocks = blocksOf((totalBlocks + 7) / 8);

    if (content + bitmapBlocks > totalBlocks) {
      error = "No space left on device";
      return false;
    }
  }

  if (totalBlocks > UINT32_MAX) {
    error = "the volume is too large";
    return false;
  }

  uint64_t next = 1;
  bitmap.length = bitmapBlocks * BlockSize;
  addSegment(next, bitmap);
  next += bitmapBlocks;
  const uint64_t extentsStart = next;
  next += blocksOf(extents.size());
  const uint64_t catalogStart = next;
  next += blocksOf(catalog.size());
  const uint64_t attributesStart = next;
  next += blocksOf(attributes.size());
  addSegment(extentsStart, extents);
  addSegment(catalogStart, catalog);
  addSegment(attributesStart, attributes);

  for (std::vector<Fork> *group : {&forks, &attributeForks}) {
    HfsBTreeWriter &tree = group == &forks ? catalog : attributes;

    for (Fork &fork : *group) {
      fork.start = static_cast<uint32_t>(next);
      setForkStart(tree.getData(fork.record) + fork.offset, fork.start);
      addSegment(next, *fork.source);
      next += blocksOf(fork.size);
    }
  }

  usedBlocks = next;
  bitmap.used = next;
  bitmap.total = totalBlocks;

  if (next < totalBlocks - 1) {
    const ByteRange range = {next * BlockSize,
                             (totalBlocks - 1) * BlockSize};
    free.push_back(range);
  }

  return true;
}

// Block 0 with the volume header at 1024, and the copy of the header at 1024
// bytes before the end of the device.
void HfsPlusWriter::Impl::buildHeader(const HfsVolumeOptions &options) {
  Bytes vh;
  vh.push_back('H');
  vh.push_back('+');
  util::appendBE16(vh, 4);
  util::appendBE32(vh, VolumeAttributes);
  util::append(vh, std::string("10.0")); // the version that last mounted it
  util::appendBE32(vh, 0);               // no journal
  util::appendBE32(vh, hfsDate(time)); // created
  util::appendBE32(vh, hfsDate(time)); // modified
  util::appendBE32(vh, 0);             // never backed up
  util::appendBE32(vh, hfsDate(time)); // checked
  util::appendBE32(vh, fileCount);
  util::appendBE32(vh, folderCount);
  util::appendBE32(vh, BlockSize);
  util::appendBE32(vh, static_cast<uint32_t>(totalBlocks));
  const uint64_t used = usedBlocks < totalBlocks ? usedBlocks + 1 : usedBlocks;
  util::appendBE32(vh, static_cast<uint32_t>(totalBlocks - used));
  util::appendBE32(vh, static_cast<uint32_t>(
                           usedBlocks < totalBlocks - 1 ? usedBlocks : 0));
  util::appendBE32(vh, ForkClumpSize);
  util::appendBE32(vh, ForkClumpSize);
  util::appendBE32(vh, nextId);
  util::appendBE32(vh, 1); // write count
  util::appendBE64(vh, 1); // encodings bitmap
  vh.resize(vh.size() + 24);
  vh.insert(vh.end(), options.volumeId, options.volumeId + 8);

  const auto appendFile = [&vh](uint64_t start, uint64_t blocks,
                                uint64_t size) {
    util::appendBE64(vh, size);
    util::appendBE32(vh, ForkClumpSize);
    util::appendBE32(vh, static_cast<uint32_t>(blocks));
    util::appendBE32(vh, static_cast<uint32_t>(start));
    util::appendBE32(vh, static_cast<uint32_t>(blocks));
    vh.resize(vh.size() + 7 * 8);
  };
  const uint64_t extentsBlocks = blocksOf(extents.size());
  const uint64_t catalogBlocks = blocksOf(catalog.size());
  const uint64_t extentsStart = 1 + bitmapBlocks;
  appendFile(1, bitmapBlocks, bitmapBlocks * BlockSize);
  appendFile(extentsStart, extentsBlocks, extents.size());
  appendFile(extentsStart + extentsBlocks, catalogBlocks, catalog.size());
  appendFile(extentsStart + extentsBlocks + catalogBlocks,
             blocksOf(attributes.size()), attributes.size());
  vh.resize(HeaderSize); // no startup file

  header.assign(BlockSize, 0);
  std::copy(vh.begin(), vh.end(), header.begin() + 1024);
  alternate = vh;
  const Segment first = {0, header.size(), header.data(), nullptr};
  segments.insert(segments.begin(), first);
  const Segment last = {deviceSize - 1024, alternate.size(), alternate.data(),
                        nullptr};
  segments.push_back(last);
}

bool HfsPlusWriter::Impl::build(const std::vector<HfsInputEntry> &entryList,
                                const HfsVolumeOptions &options,
                                std::string &error) {
  input = &entryList;
  entries = entryList.size();
  time = options.time;

  if (!checkEntries(error))
    return false;

  attributed.assign(entries, false);

  for (size_t i = 0; i < entries; ++i)
    attributed[i] = !entryList[i].attributes.empty();

  if (!assignIds(error) || !listItems(error) ||
      !buildCatalog(options, error) || !buildAttributes(options, error))
    return false;

  if (!extents.finish(error) || !allocate(options, error))
    return false;

  buildHeader(options);
  return true;
}

HfsPlusWriter::HfsPlusWriter() : impl(new Impl) {}

HfsPlusWriter::~HfsPlusWriter() {}

bool HfsPlusWriter::build(const std::vector<HfsInputEntry> &entries,
                          const HfsVolumeOptions &options,
                          std::string &error) {
  impl.reset(new Impl);
  return impl->build(entries, options, error);
}

uint64_t HfsPlusWriter::size() const { return impl->deviceSize; }

bool HfsPlusWriter::read(uint64_t offset, uint8_t *buffer, size_t count,
                         std::string &error) const {
  if (offset > size() || count > size() - offset) {
    error = "read outside of the volume";
    return false;
  }

  memset(buffer, 0, count);
  const uint64_t end = offset + count;
  const std::vector<Segment> &segments = impl->segments;
  // The first segment that ends behind the offset.
  std::vector<Segment>::const_iterator it = std::partition_point(
      segments.begin(), segments.end(), [offset](const Segment &segment) {
        return segment.offset + segment.length <= offset;
      });

  for (; it != segments.end() && it->offset < end; ++it) {
    const uint64_t from = std::max(offset, it->offset);
    const uint64_t to = std::min(end, it->offset + it->length);
    uint8_t *out = buffer + (from - offset);
    const size_t part = static_cast<size_t>(to - from);

    if (it->bytes)
      memcpy(out, it->bytes + (from - it->offset), part);
    else if (!it->source->read(from - it->offset, out, part, error))
      return false;
  }

  return true;
}

DiskVolume HfsPlusWriter::getDiskVolume() const {
  DiskVolume volume;
  volume.contents = this;
  volume.partitionType = "48465300-0000-11aa-aa11-00306543ecac";
  volume.udifType = "Apple_HFS";
  volume.freeRanges = impl->free;
  return volume;
}

bool HfsPlusWriter::Impl::checkLimit(const HfsVolumeOptions &options,
                                     std::string &error) const {
  if (catalog.getRecordBytes() + attributes.getRecordBytes() <=
      options.metadataLimit)
    return true;

  error = "the names and attributes need more than " +
          std::to_string(options.metadataLimit) + " bytes of memory";
  return false;
}

} // namespace image
