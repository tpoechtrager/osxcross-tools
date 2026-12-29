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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "archive/archive-output.h"

#include <algorithm>

#include "archive/apple-doubles.h"
#include "common/base/util/text.h"
#include "common/formats/archive/apple-double.h"

namespace archive {

namespace {

const size_t BlockSize = 1024 * 1024;
const char Sequester[] = "__MACOSX";

} // unnamed namespace

bool ArchiveOutput::check(bool good, const std::string &error) {
  if (!good) {
    console.error(error);
    broken = true;
  }

  return good;
}

std::string ArchiveOutput::nameOf(const copy::Item &item) const {
  if (!item.relative.empty())
    return prefix + item.relative;

  return prefix.substr(0, prefix.empty() ? 0 : prefix.size() - 1);
}

bool ArchiveOutput::enterDirectory(const copy::Item &item,
                                   const copy::Attributes &attributes) {
  if (broken)
    return false;

  std::string error;
  const std::string name = nameOf(item);

  // A directory __MACOSX of the source may be there for --sequesterRsrc.
  if (!directories.count(name) &&
      !check(addDirectory(name, item.info, item.info.mode, error), error))
    return false;

  directories.insert(name);
  open.push_back(item.relative.empty() ? copy::Attributes() : attributes);
  return true;
}

void ArchiveOutput::leaveDirectory(const copy::Item &item) {
  if (open.empty())
    return;

  if (!broken)
    addAttributes(item, open.back());

  open.pop_back();
}

copy::Output::Outcome
ArchiveOutput::file(const copy::Item &item, const Source &data,
                    const copy::Attributes &attributes) {
  if (broken)
    return FAILED;

  std::string error;
  uint8_t none = 0;
  // Without data there is no read that would notice a change.
  const bool added =
      (data.size() != 0 || data.read(0, &none, 0, error)) &&
      addFile(nameOf(item), item.info, item.info.mode, item.info.linkCount,
              data, error);

  if (!check(added, item.display + ": " + error))
    return FAILED;

  addAttributes(item, attributes);
  return COPIED;
}

bool ArchiveOutput::symlink(const copy::Item &item) {
  std::string error;
  return !broken && check(addSymlink(nameOf(item), item.info, error), error);
}

bool ArchiveOutput::addParents(const std::string &name,
                               const platform::TreeEntry &info) {
  for (size_t slash = name.find('/'); slash != std::string::npos;
       slash = name.find('/', slash + 1)) {
    const std::string parent = name.substr(0, slash);
    std::string error;

    if (directories.insert(parent).second &&
        !check(addDirectory(parent, info, 0775, error), error))
      return false;
  }

  return true;
}

void ArchiveOutput::addAttributes(const copy::Item &item,
                                  const copy::Attributes &attributes) {
  if (attributes.empty())
    return;

  std::vector<uint8_t> bytes;
  std::string error;

  copy::Attributes stored = attributes;
  encodeQuarantine(stored);

  if (!writeAppleDouble(stored, bytes, error)) {
    console.error(item.display, error);
    return;
  }

  const std::string path = nameOf(item);
  const size_t slash = path.rfind('/');
  std::string name =
      (slash == std::string::npos ? "" : path.substr(0, slash + 1)) +
      "._" + path.substr(slash + 1);

  if (sequester)
    name = std::string(Sequester) + "/" + name;

  // Apple's ditto writes the attributes over an entry of that name. A file
  // that the archive does not get is no conflict.
  if (util::startsWith(name, prefix) && isArchived &&
      isArchived(name.substr(prefix.size()))) {
    console.warning(item.display + ": the extended attributes are left out, "
                                   "as " +
                    (sequester ? name : "._" + item.name) +
                    " is a file of its own");
    return;
  }

  if (sequester && !addParents(name, item.info))
    return;

  const unsigned linkCount =
      item.info.type == platform::FILE_DIRECTORY ? item.info.linkCount : 1;
  // An AppleDouble file is no program.
  platform::TreeEntry own = item.info;
  own.device = own.file = 0;
  check(addFile(name, own, item.info.mode & 0666, linkCount,
                MemorySource(bytes), error),
        error);
}

CpioEntry CpioOutput::makeEntry(const std::string &name,
                                const platform::TreeEntry &info,
                                uint32_t mode) const {
  CpioEntry entry;
  entry.name = name.empty() ? "." : "./" + name;
  entry.mode = mode;
  entry.uid = info.uid;
  entry.gid = info.gid;
  entry.nlink = 1;
  // Before 1970, the low 32 bits, as Apple's tool writes them.
  entry.mtime = info.modificationTime < 0
                    ? static_cast<uint32_t>(info.modificationTime)
                    : static_cast<uint64_t>(info.modificationTime);
  return entry;
}

bool CpioOutput::addDirectory(const std::string &name,
                              const platform::TreeEntry &info, unsigned mode,
                              std::string &error) {
  // The directory "." comes first, also with --keepParent.
  if (next == 0 && !name.empty()) {
    if (!addDirectory("", info, mode, error))
      return false;
  }

  CpioEntry entry = makeEntry(name, info, 0040000 | mode);
  entry.ino = next++;
  entry.nlink = info.linkCount;
  return writer.addEntry(entry, error);
}

bool CpioOutput::addFile(const std::string &name,
                         const platform::TreeEntry &info, unsigned mode,
                         unsigned linkCount, const Source &data,
                         std::string &error) {
  CpioEntry entry = makeEntry(name, info, 0100000 | mode);
  entry.size = data.size();
  entry.nlink = linkCount;

  if (linkCount > 1 && info.file != 0) {
    const auto found = inodes.insert(std::make_pair(
        std::make_pair(info.device, info.file), next));
    entry.ino = found.first->second;
    next += found.second ? 1 : 0;
  } else {
    entry.ino = next++;
  }

  if (!writer.addEntry(entry, error))
    return false;

  std::vector<uint8_t> block(BlockSize);

  for (uint64_t at = 0; at < entry.size; at += BlockSize) {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(BlockSize, entry.size - at));

    if (!data.read(at, block.data(), size, error) ||
        !writer.writeData(block.data(), size, error))
      return false;
  }

  return true;
}

bool CpioOutput::addSymlink(const std::string &name,
                            const platform::TreeEntry &info,
                            std::string &error) {
  // With the mode of a link on macOS.
  CpioEntry entry = makeEntry(name, info, 0120755);
  entry.ino = next++;
  entry.size = info.link.size();
  return writer.addEntry(entry, error) &&
         writer.writeData(
             reinterpret_cast<const uint8_t *>(info.link.data()),
             info.link.size(), error);
}

bool ZipOutput::addDirectory(const std::string &name,
                             const platform::TreeEntry &info, unsigned mode,
                             std::string &error) {
  // The root of a source without --keepParent.
  if (name.empty())
    return true;

  count++;
  writer.setOwner(info.uid, info.gid);
  return writer.addDirectory(name, mode, info.modificationTime, error);
}

bool ZipOutput::addFile(const std::string &name,
                        const platform::TreeEntry &info, unsigned mode,
                        unsigned, const Source &data, std::string &error) {
  count++;
  writer.setOwner(info.uid, info.gid);
  return writer.addFile(name, mode, info.modificationTime, data, error);
}

bool ZipOutput::addSymlink(const std::string &name,
                           const platform::TreeEntry &info,
                           std::string &error) {
  count++;
  return writer.addSymlink(name, info.link, info.modificationTime, error);
}

} // namespace archive
