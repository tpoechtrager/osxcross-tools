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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/


#include "files/attributes.h"

#include <algorithm>
#include <cerrno>
#include <vector>

#include "common/base/platform/attributes.h"
#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/util/text.h"
#include "common/formats/archive/apple-double.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/compress/output-sink.h"

namespace files {

namespace {

// Far more than a resource fork holds, and little enough to keep in memory.
const uint64_t MaxAttributeSize = 64u << 20;

bool setAttribute(const std::string &path, const std::string &name,
                  const std::vector<uint8_t> &data,
                  AttributeFailures &failures) {
  if (platform::writeEntryAttribute(path, name, data))
    return true;

  failures.add(path, name, platform::getErrorMessage(errno));
  return false;
}

// Sets the attributes of the AppleDouble file 'name' of 'dir' on the entry
// 'owner' beside it. True if all of them were set.
bool mergeFile(platform::Directory &dir, const std::string &path,
               const std::string &name, const std::string &owner,
               AttributeFailures &failures) {
  platform::FileReader reader;

  if (!dir.openFile(name, reader) || reader.getSize() > MaxAttributeSize)
    return false;

  std::vector<uint8_t> data(static_cast<size_t>(reader.getSize()));
  size_t count = 0;
  std::vector<platform::Attribute> attributes;

  if (!reader.read(0, data.data(), data.size(), count) ||
      count != data.size() || !archive::parseAppleDouble(data, attributes))
    return false;

  bool all = true;

  for (const platform::Attribute &attribute : attributes) {
    if (!setAttribute(path + "/" + owner, attribute.name, attribute.data,
                      failures))
      all = false;
  }

  return all;
}

void mergeDirectory(platform::Directory &dir, const std::string &path,
                    AttributeFailures &failures) {
  std::vector<std::string> names;
  platform::FileInfo self, info;

  if (!dir.listNames(names, 1ull << 30) ||
      !platform::getFileInfo(path, false, self))
    return;

  bool removed = false;

  for (const std::string &name : names) {
    if (!dir.getInfo(name, info))
      continue;

    if (info.type == platform::FILE_DIRECTORY) {
      platform::Directory child;

      if (dir.openChild(name, child))
        mergeDirectory(child, path + "/" + name, failures);

      continue;
    }

    if (info.type != platform::FILE_REGULAR || name.size() <= 2 ||
        name.compare(0, 2, "._") != 0 ||
        !std::binary_search(names.begin(), names.end(), name.substr(2)) ||
        !mergeFile(dir, path, name, name.substr(2), failures))
      continue;

    // The payload may have made the directory read-only.
    if (!dir.removeFile(name) &&
        (!dir.setMode(self.mode | 0200, false) || !dir.removeFile(name)))
      failures.add(path, name, platform::getErrorMessage(errno));
    else
      removed = true;
  }

  if (removed) {
    // As the extraction left it.
    dir.setMode(self.mode, false);
    dir.setModificationTime(self.modificationTime / 1000000000,
                            static_cast<uint32_t>(self.modificationTime %
                                                  1000000000));
  }
}

} // unnamed namespace

void AttributeFailures::add(const std::string &path, const std::string &name,
                            const std::string &reason) {
  if (example.empty())
    example = "'" + util::escape(name) + "' of '" + util::escape(path) +
              "': " + reason;
}

void AttributeFailures::warn(const std::string &what,
                             std::ostream &err) const {
  if (!example.empty())
    err << "pkgutil: warning: " << what << ", such as " << example << "\n";
}

void restoreAttributes(const archive::XarReader &reader,
                       const std::string &target,
                       AttributeFailures &failures) {
  const archive::MemberChecks checks;

  for (const archive::XarFile &file : reader.files()) {
    for (const archive::XarAttribute &attribute : reader.attributes(file)) {
      const std::string path = target + "/" + file.path;
      compress::MemorySink value;
      std::string error = "the table does not say where its value is";

      if (!attribute.data.hasData ||
          attribute.data.size > MaxAttributeSize ||
          !archive::readMember(reader, attribute.data, value, checks, error)) {
        failures.add(path, attribute.name, error);
        continue;
      }

      setAttribute(path, attribute.name, value.bytes, failures);
    }
  }
}

void mergeAppleDouble(const std::string &directory,
                      AttributeFailures &failures) {
  platform::Directory root;

  if (root.openRoot(directory))
    mergeDirectory(root, directory, failures);
}

} // namespace files
