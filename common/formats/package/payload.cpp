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
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "common/base/macho/file.h"
#include "common/base/util/cksum.h"
#include "common/formats/archive/cpio-writer.h"
#include "common/formats/package/cpio-entries.h"

namespace package {

namespace {

// Limits of the fields of a cpio archive in the odc format.
const uint64_t MaxCpioValue = 0777777;           // six octal digits
const uint64_t MaxCpioFileSize = 077777777777ull; // eleven
// Apple's pkgbuild leaves out a file of a longer name without a word.
const size_t MaxNameLength = 254;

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
      reason = "has a name of more than 254 bytes";
    else if (getName(info).size() >= MaxCpioValue)
      reason = "has a path that is too long";
    else if (time < 0 || time > int64_t(UINT32_MAX))
      reason = "has a modification time before 1970 or after 2106";
    else if (info.type == platform::FILE_REGULAR &&
             info.size > MaxCpioFileSize)
      reason = "is a file of 8 GiB or more, which needs --large-payload";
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
        files.insert(FileKey(info.device, info.file)).second)
      ++inodes;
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

} // unnamed namespace

bool writePayload(const Tree &tree, const PayloadSettings &settings,
                  compress::Sink &output, PayloadContents &contents,
                  std::string &error) {
  contents = PayloadContents();

  if (!checkLimits(tree, settings, error))
    return false;

  archive::CpioWriter cpio(output, archive::PAD_PAST_TRAILER);
  CpioEntries entries(cpio, tree);
  std::map<FileKey, size_t> firstNames;
  contents.bom.reserve(tree.entries.size());

  for (size_t i = 0; i < tree.entries.size(); ++i) {
    const Entry &entry = tree.entries[i];
    const platform::TreeEntry &info = entry.info;

    archive::BomEntry bom;
    bom.parent = i ? entry.parent : archive::NoBomEntry;
    bom.name = i ? entry.name : ".";
    getOwner(info, settings, bom.uid, bom.gid);
    bom.mtime = static_cast<uint32_t>(getTime(info, settings));

    archive::CpioEntry header;
    header.name = getName(info);
    header.uid = bom.uid;
    header.gid = bom.gid;
    header.mtime = bom.mtime;
    uint32_t nlink = 1;
    std::unique_ptr<FileSummary> summary;

    if (info.type == platform::FILE_DIRECTORY) {
      bom.type = archive::BOM_DIRECTORY;
      bom.mode = 040000 | info.mode;
      bom.size = archive::bomDirectorySize(entry.diskEntries);
      nlink = entry.diskEntries + 2;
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
      nlink = info.linkCount;
      summary.reset(new FileSummary(info.size));
      const auto first =
          firstNames.insert(std::make_pair(FileKey(info.device, info.file), i));

      if (!first.second)
        bom.linkOf = first.first->second;
    }

    header.mode = bom.mode;

    if (!entries.add(i, header, nlink, summary.get(), error))
      return false;

    if (summary)
      summary->finish(bom);

    contents.bom.push_back(std::move(bom));
  }

  if (!cpio.finish(error))
    return false;

  setStatistics(contents);
  return true;
}

} // namespace package
