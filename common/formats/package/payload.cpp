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

#include "common/formats/package/payload.h"

#include <algorithm>
#include <cerrno>
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "common/base/macho/file.h"
#include "common/base/platform/attributes.h"
#include "common/base/util/cksum.h"
#include "common/formats/archive/apple-double.h"
#include "common/formats/archive/cpio-writer.h"
#include "common/formats/package/cpio-entries.h"

namespace package {

namespace {

// Limits of the fields of a cpio archive in the odc format.
const uint64_t MaxCpioValue = 0777777;           // six octal digits
const uint64_t MaxCpioFileSize = 077777777777ull; // eleven
// Installer unpacks names up to this length. Apple's pkgbuild leaves out a file
// with a name of 255 bytes without a message.
const size_t MaxNameLength = 255;

typedef std::pair<uint64_t, uint64_t> FileKey;

// Computes what the Bom says of a file while its bytes pass by: the checksum,
// and for a Mach-O file the slices and their checksums.
class FileSummary : public compress::Sink {
public:
  explicit FileSummary(uint64_t size)
      : size(size), position(0), headerDone(false), universal(false) {}

  bool write(const uint8_t *data, size_t length) override {
    whole.update(data, length);

    if (headerDone) {
      addToSlices(position, data, length);
      position += length;
      return true;
    }

    const size_t wanted = static_cast<size_t>(
        std::min<uint64_t>(size, macho::MaxContainerHeaderSize));
    header.insert(header.end(), data, data + length);
    position += length;

    if (header.size() >= wanted)
      parseHeader();

    return true;
  }

  // The values of the file for 'entry', after all of its bytes.
  void finish(archive::BomEntry &entry) {
    if (!headerDone)
      parseHeader();

    entry.checksum = whole.finish();
    entry.universal = universal;
    entry.archs.clear();

    for (const Slice &slice : slices) {
      const archive::BomArch arch = {
          slice.cputype, slice.cpusubtype, static_cast<uint32_t>(slice.size),
          universal ? slice.sum.finish() : entry.checksum};
      entry.archs.push_back(arch);
    }
  }

private:
  struct Slice {
    uint32_t cputype;
    uint32_t cpusubtype;
    uint64_t offset;
    uint64_t size;
    util::PosixCksum sum;
  };

  void parseHeader() {
    headerDone = true;
    macho::Container container;
    std::string ignored;

    if (macho::parseContainerHeader(header.data(), header.size(), size,
                                    container, ignored)) {
      universal = container.fat;

      for (const macho::Slice &slice : container.slices)
        slices.push_back({slice.cpuType, slice.cpuSubtype, slice.offset,
                          slice.size, util::PosixCksum()});

      addToSlices(0, header.data(), header.size());
    }

    std::vector<uint8_t>().swap(header);
  }

  // 'data' is the part of the file at 'offset'.
  void addToSlices(uint64_t offset, const uint8_t *data, size_t length) {
    if (!universal)
      return;

    for (Slice &slice : slices) {
      const uint64_t begin = std::max(offset, slice.offset);
      const uint64_t end =
          std::min(offset + length, slice.offset + slice.size);

      if (begin < end)
        slice.sum.update(data + (begin - offset),
                         static_cast<size_t>(end - begin));
    }
  }

  const uint64_t size;
  uint64_t position;
  bool headerDone;
  bool universal;
  std::vector<uint8_t> header;
  std::vector<Slice> slices;
  util::PosixCksum whole;
};

std::string getName(const platform::TreeEntry &info) {
  return info.path.empty() ? "." : "./" + info.path;
}

int64_t getTime(const platform::TreeEntry &info,
                const PayloadSettings &settings) {
  return std::min(info.modificationTime, settings.maxTime);
}

void getOwner(const platform::TreeEntry &info, const PayloadSettings &settings,
              uint32_t &uid, uint32_t &gid) {
  const bool kept =
      settings.ownership == OWNERSHIP_PRESERVE ||
      (settings.ownership == OWNERSHIP_PRESERVE_OTHER &&
       info.uid != settings.userId);
  uid = kept ? info.uid : 0;
  gid = kept ? info.gid : 0;
}

// What the fields of cpio and Bom cannot hold.
bool checkLimits(const Tree &tree, const PayloadSettings &settings,
                 std::string &error) {
  std::set<FileKey> files;
  uint64_t inodes = 0;

  for (const Entry &entry : tree.entries) {
    const platform::TreeEntry &info = entry.info;
    uint32_t uid, gid;
    getOwner(info, settings, uid, gid);
    const int64_t time = getTime(info, settings);
    const char *reason = nullptr;

    if (entry.name.size() > MaxNameLength)
      reason = "has a name of more than 255 bytes";
    else if (getName(info).size() >= MaxCpioValue)
      reason = "has a path that is too long";
    else if (time < 0 || time > int64_t(UINT32_MAX))
      reason = "has a modification time before 1970 or after 2106";
    else if (info.type == platform::FILE_REGULAR && !settings.largePayload &&
             info.size > MaxCpioFileSize)
      reason = "is a file of 8 GiB or more, which needs --large-payload";
    else if (info.type == platform::FILE_REGULAR && info.linkCount > 1 &&
             info.size > MaxCpioFileSize)
      reason = "is a file of 8 GiB or more with several names, which is not "
               "supported";
    else if (uid > MaxCpioValue || gid > MaxCpioValue)
      reason = "has an owner or group above 262143";
    else if (info.linkCount > MaxCpioValue ||
             uint64_t(entry.diskEntries) + 2 > MaxCpioValue)
      reason = "has more than 262141 entries or names";

    if (reason) {
      error = "'" + printablePath(info.path) + "' " + reason;
      return false;
    }

    if (info.type != platform::FILE_REGULAR ||
        files.insert(FileKey(info.device, info.file)).second) {
      ++inodes;

      // Each further segment of a large file has a number of its own.
      if (info.type == platform::FILE_REGULAR && settings.largePayload &&
          info.size / 8 >= settings.segmentSize)
        inodes += (info.size - 1) / settings.segmentSize;
    }
  }

  // One more number is that of the trailer.
  if (inodes >= MaxCpioValue) {
    error = "the folder has more than 262142 files and directories";
    return false;
  }

  return true;
}

// installKBytes and the first total of the Bom, as pkgbuild --root computes
// them: a directory counts with the size that macOS reports for it.
void setStatistics(PayloadContents &contents) {
  uint64_t blocks = 0, largestDirectory = 0;

  for (const archive::BomEntry &entry : contents.bom) {
    if (entry.linkOf != archive::NoBomEntry)
      continue;

    blocks += (entry.size + 511) / 512;

    if (entry.type == archive::BOM_DIRECTORY)
      largestDirectory = std::max(largestDirectory, entry.size);
  }

  contents.installKBytes = blocks / 2;
  contents.numberOfFiles = contents.bom.size();
  contents.totals = archive::sumBomTotals(contents.bom);

  if (contents.totals.empty())
    contents.totals.push_back(archive::BomTotal());

  contents.totals[0].size = static_cast<uint32_t>(
      std::max<uint64_t>(contents.totals[0].size, largestDirectory));
}

// As pkgbuild --component computes them: the entries of the components alone,
// which are those with a checksum flag, each name of a hard link counts, and
// so do the sizes of the directories.
void setComponentStatistics(PayloadContents &contents) {
  std::map<uint32_t, size_t> positions;
  uint64_t bytes = 0;
  contents.totals.assign(1, archive::BomTotal());

  for (const archive::BomEntry &entry : contents.bom) {
    if (!entry.summed)
      continue;

    ++contents.numberOfFiles;
    bytes += entry.size;

    if (entry.archs.empty())
      contents.totals[0].size += static_cast<uint32_t>(entry.size);

    for (const archive::BomArch &arch : entry.archs) {
      const auto position = positions.insert(
          std::make_pair(arch.cputype, contents.totals.size()));

      if (position.second) {
        const archive::BomTotal total = {arch.cputype, 0};
        contents.totals.push_back(total);
      }

      contents.totals[position.first->second].size += arch.size;
    }
  }

  contents.installKBytes = bytes / 1024;
}

// Writes the entries of a tree one after the other into the cpio archive and
// the Bom. A directory is pending until its contents are written, because its
// "._" entry follows them.
class Writer {
public:
  Writer(const Tree &tree, const PayloadSettings &settings,
         compress::Sink &output, PayloadContents &contents)
      : tree(tree), settings(settings), contents(contents),
        cpio(output, archive::PAD_PAST_TRAILER),
        entries(cpio, tree,
                settings.largePayload ? settings.segmentSize : 0),
        positions(tree.entries.size()) {}

  bool write(std::string &error) {
    contents.bom.reserve(tree.entries.size());

    for (size_t i = 1; i < tree.entries.size(); ++i)
      if (tree.entries[i].name.compare(0, 2, "._") == 0)
        companionNames.insert(
            std::make_pair(tree.entries[i].parent, tree.entries[i].name));

    for (size_t i = 0; i < tree.entries.size(); ++i) {
      if (!closeDirectories(tree.entries[i].parent, error) ||
          !writeEntry(i, error))
        return false;

      if (tree.entries[i].info.type == platform::FILE_DIRECTORY)
        pending.push_back(i);
      else if (!writeAttributes(i, error))
        return false;
    }

    return closeDirectories(0, error) && cpio.finish(error);
  }

private:
  // Finishes the pending directories down to 'parent', which stays pending.
  // The root has no attributes in a package.
  bool closeDirectories(size_t parent, std::string &error) {
    while (!pending.empty() && pending.back() != parent &&
           pending.back() != 0) {
      if (!writeAttributes(pending.back(), error))
        return false;

      pending.pop_back();
    }

    return true;
  }

  bool writeEntry(size_t index, std::string &error) {
    const Entry &entry = tree.entries[index];
    const platform::TreeEntry &info = entry.info;

    archive::BomEntry bom;
    bom.parent = index ? positions[entry.parent] : archive::NoBomEntry;
    bom.name = index ? entry.name : ".";
    getOwner(info, settings, bom.uid, bom.gid);
    bom.mtime = static_cast<uint32_t>(getTime(info, settings));

    archive::CpioEntry header;
    header.name = getName(info);
    header.uid = bom.uid;
    header.gid = bom.gid;
    header.mtime = bom.mtime;
    std::unique_ptr<FileSummary> summary;

    if (info.type == platform::FILE_DIRECTORY) {
      bom.type = archive::BOM_DIRECTORY;
      bom.mode = 040000 | info.mode;
      bom.size = archive::bomDirectorySize(entry.diskEntries);
    } else if (info.type == platform::FILE_SYMLINK) {
      // Linux reports 0777 for links.
      bom.type = archive::BOM_SYMLINK;
      bom.mode = 0120755;
      bom.size = info.link.size();
      bom.target = info.link;
      util::PosixCksum sum;
      sum.update(reinterpret_cast<const uint8_t *>(info.link.data()),
                 info.link.size());
      bom.checksum = sum.finish();
    } else {
      bom.type = archive::BOM_FILE;
      bom.mode = 0100000 | info.mode;
      bom.size = info.size;
      summary.reset(new FileSummary(info.size));
      const auto first = firstNames.insert(std::make_pair(
          FileKey(info.device, info.file), contents.bom.size()));

      if (!first.second)
        bom.linkOf = first.first->second;
    }

    header.mode = bom.mode;

    // The Bom only names a directory that leads to the components.
    if (entry.between) {
      bom.summed = false;
      bom.mode = index ? 040755 : 0;
      bom.size = 0;
      bom.mtime = 0;
    }

    if (!entries.add(index, header, getLinkCount(index), summary.get(), error))
      return false;

    if (summary)
      summary->finish(bom);

    positions[index] = contents.bom.size();
    contents.bom.push_back(std::move(bom));
    return true;
  }

  // The nlink of the cpio entry.
  uint32_t getLinkCount(size_t index) const {
    const Entry &entry = tree.entries[index];

    if (entry.info.type == platform::FILE_DIRECTORY)
      return entry.diskEntries + 2;

    return entry.info.type == platform::FILE_REGULAR ? entry.info.linkCount : 1;
  }

  // The "._" entry of 'index', if it has extended attributes.
  bool writeAttributes(size_t index, std::string &error) {
    if (index == 0 || tree.entries[index].between)
      return true;

    const Entry &entry = tree.entries[index];
    const platform::TreeEntry &info = entry.info;
    std::vector<platform::Attribute> attributes;

    if (!readAttributes(info, attributes, error))
      return false;

    if (attributes.empty())
      return true;

    const std::string name = "._" + entry.name;
    const std::string shown = "'" + printablePath(info.path) + "'";

    if (name.size() > MaxNameLength) {
      error = shown + " has extended attributes and a name of more than 253 "
                      "bytes";
      return false;
    }

    if (companionNames.count(std::make_pair(entry.parent, name))) {
      error = shown + " has extended attributes, and '" + printablePath(name) +
              "' is there too";
      return false;
    }

    std::vector<uint8_t> data;
    archive::encodeQuarantine(attributes);

    if (!archive::writeAppleDouble(attributes, data, error)) {
      error = shown + ": " + error;
      return false;
    }

    archive::BomEntry bom;
    bom.parent = positions[entry.parent];
    bom.name = name;
    // The Bom has the mode of the entry itself, the archive that of a file.
    bom.mode = contents.bom[positions[index]].mode;
    bom.summed = false;

    archive::CpioEntry header;
    const std::string path = getName(info);
    header.name = path.substr(0, path.size() - entry.name.size()) + name;
    header.mtime = static_cast<uint64_t>(getTime(info, settings));

    if (info.type == platform::FILE_DIRECTORY)
      header.mode = 0100000 | (info.mode & 0666);
    else if (info.type == platform::FILE_SYMLINK)
      header.mode = 0100644;
    else
      header.mode = bom.mode;

    contents.bom.push_back(std::move(bom));
    return entries.addCompanion(index, header, getLinkCount(index), data,
                                error);
  }

  // Whether the path still leads to the entry that was collected, and does
  // so without a link on the way: attributes are read by the path.
  bool isStillThere(const platform::TreeEntry &entry) const {
    platform::FileInfo named, below;
    return platform::getFileInfo(tree.root + "/" + entry.path, false, named) &&
           platform::getFileInfoBelow(tree.root, entry.path, below) &&
           named.device == entry.device && named.file == entry.file &&
           below.device == entry.device && below.file == entry.file;
  }

  bool readAttributes(const platform::TreeEntry &entry,
                      std::vector<platform::Attribute> &attributes,
                      std::string &error) const {
    const std::string &path = entry.path;
    const std::string full = tree.root + "/" + path;
    std::vector<std::string> names;

    if (!platform::listAttributes(full, names)) {
      if (errno == ENOTSUP || errno == EOPNOTSUPP)
        return true;

      error = "cannot read the attributes of '" + printablePath(path) + "'";
      return false;
    }

    if (names.empty())
      return true;

    const std::string changed =
        "'" + printablePath(path) + "' changed while it was packed";

    if (!isStillThere(entry)) {
      error = changed;
      return false;
    }

    for (const std::string &name : names) {
      platform::Attribute attribute;
      attribute.name = name;

      if (!platform::readEntryAttribute(full, name, attribute.data)) {
        error = "cannot read the attribute " + name + " of '" +
                printablePath(path) + "'";
        return false;
      }

      attributes.push_back(std::move(attribute));
    }

    if (!isStillThere(entry)) {
      error = changed;
      return false;
    }

    return true;
  }

  const Tree &tree;
  const PayloadSettings &settings;
  PayloadContents &contents;
  archive::CpioWriter cpio;
  CpioEntries entries;
  std::vector<size_t> positions; // in the Bom, by the index in the tree
  std::vector<size_t> pending;   // the directories that are not finished
  std::map<FileKey, size_t> firstNames; // in the Bom
  std::set<std::pair<size_t, std::string>> companionNames; // in the tree
};

} // unnamed namespace

PayloadSettings makePayloadSettings(Ownership ownership, int64_t signingTime) {
  PayloadSettings settings;
  settings.ownership = ownership;
  settings.userId = platform::getUserId();
  std::string value;

  if (platform::getEnvironment("SOURCE_DATE_EPOCH", value) && !value.empty())
    settings.maxTime = signingTime;

  return settings;
}

Decision acceptPayloadEntry(const Tree &, const Entry &entry,
                            std::string &reason) {
  const platform::TreeEntry &info = entry.info;
  const std::string name = "'" + printablePath(info.path) + "'";

  if (info.type == platform::FILE_REGULAR &&
      entry.name.compare(0, 2, "._") == 0) {
    reason = name + " is not packed: names that start with \"._\" hold "
                    "extended attributes in a package";
    return LEAVE_OUT;
  }

  if (info.type != platform::FILE_OTHER)
    return TAKE;

  if (info.special == platform::SPECIAL_SOCKET) {
    reason = name + " is a socket and is not packed";
    return LEAVE_OUT;
  }

  reason = name + " is a FIFO or device, which a package cannot hold";
  return REFUSE;
}

bool writePayload(const Tree &tree, const PayloadSettings &settings,
                  compress::Sink &output, PayloadContents &contents,
                  std::string &error) {
  contents = PayloadContents();

  if (!checkLimits(tree, settings, error))
    return false;

  Writer writer(tree, settings, output, contents);

  if (!writer.write(error))
    return false;

  if (tree.entries[0].between)
    setComponentStatistics(contents);
  else
    setStatistics(contents);

  return true;
}

} // namespace package
